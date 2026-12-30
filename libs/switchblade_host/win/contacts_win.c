// Native Windows Contacts source: the Windows Contacts folder (known folder FOLDERID_Contacts)
// with its .vcf vCards and .contact XML cards, read into the same lossless TSV feed the macOS
// CNContactStore slice emits. No UI automation and no clicks: local files only, with an honest
// "unsupported" status when the folder is absent.
//
// WinRT ContactManager needs package identity and a contacts capability this unpackaged app cannot
// hold, and Outlook COM automation launches (or attaches to) the mail client and can block on a
// profile prompt, so neither is read here. Outlook users can still put exported vCards in the
// Windows Contacts folder.
//
// ABI parity: symbol names stay switchblade_mac_* on every OS (libs/switchblade_host/mac/
// switchblade_abi.h). Enumeration runs on a worker thread and publishes through an SRWLOCK-guarded
// last-wins slot with a non-destructive, row-aligned read, mirroring G2TsvSlot from the macOS shim.
//
// For hermetic tests only, SWITCHBLADE_CONTACTS_DIR may point the reader at a synthetic folder.

#define WIN32_LEAN_AND_MEAN 1
#define _WIN32_WINNT 0x0A00
#define _CRT_SECURE_NO_WARNINGS 1
#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <process.h>
#include <shlobj.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "switchblade_abi.h"

// os_win.c owns the single weak reference to the Windows UI shell's event inbox.
extern void switchblade_win_post_menu(uint64_t host, int32_t code);

#define SB_CONTACTS_MAX_BYTES (1024u * 1024u)
#define SB_CONTACTS_MAX_FILES 4096u
#define SB_CONTACTS_MAX_FIELDS 24u
#define SB_CONTACTS_FIELD_MAX 1024u
#define SB_CONTACTS_PATH_MAX 2048u

// ---------------------------------------------------------------------------------------------
// Bounded UTF-8 output with TSV escaping.
// ---------------------------------------------------------------------------------------------

typedef struct {
    char  *p;
    size_t n;
    size_t cap;
    bool   overflow;
} SbOut;

static void sb_out_init(SbOut *o) {
    o->p = NULL;
    o->n = 0u;
    o->cap = 0u;
    o->overflow = false;
}

static void sb_out_reserve(SbOut *o, size_t add) {
    if (o->overflow) return;
    if (add > SB_CONTACTS_MAX_BYTES - 1u || o->n > SB_CONTACTS_MAX_BYTES - 1u - add) {
        o->overflow = true;
        return;
    }
    size_t need = o->n + add + 1u;
    if (need <= o->cap) return;
    size_t cap = o->cap ? o->cap : 4096u;
    while (cap < need) cap *= 2u;
    char *q = (char *)realloc(o->p, cap);
    if (!q) {
        o->overflow = true;
        return;
    }
    o->p = q;
    o->cap = cap;
}

static void sb_out_bytes(SbOut *o, const char *s, size_t n) {
    if (!s || n == 0u) return;
    sb_out_reserve(o, n);
    if (o->overflow) return;
    memcpy(o->p + o->n, s, n);
    o->n += n;
    o->p[o->n] = 0;
}

static void sb_out_cstr(SbOut *o, const char *s) {
    if (s) sb_out_bytes(o, s, strlen(s));
}

static void sb_out_byte(SbOut *o, char c) {
    sb_out_bytes(o, &c, 1u);
}

// One TSV field: backslash, tab, and line breaks are escaped exactly like g2_tsv_escape.
static void sb_out_tsv(SbOut *o, const char *s) {
    if (!s) return;
    for (const unsigned char *q = (const unsigned char *)s; *q; q++) {
        switch (*q) {
            case '\\': sb_out_cstr(o, "\\\\"); break;
            case '\t': sb_out_cstr(o, "\\t"); break;
            case '\n': sb_out_cstr(o, "\\n"); break;
            case '\r': sb_out_cstr(o, "\\r"); break;
            default: sb_out_byte(o, (char)*q); break;
        }
    }
}

static char *sb_utf8_from_wide(const wchar_t *w) {
    if (!w) return NULL;
    int n = (int)wcslen(w);
    if (n <= 0) return NULL;
    int need = WideCharToMultiByte(CP_UTF8, 0, w, n, NULL, 0, NULL, NULL);
    if (need <= 0) return NULL;
    char *out = (char *)malloc((size_t)need + 1u);
    if (!out) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, w, n, out, need, NULL, NULL) != need) {
        free(out);
        return NULL;
    }
    out[need] = 0;
    return out;
}

// ---------------------------------------------------------------------------------------------
// File reading (UTF-8, UTF-16 BOM, or the active ANSI code page as a fallback)
// ---------------------------------------------------------------------------------------------

static char *sb_read_text_file(const wchar_t *path, size_t *out_len) {
    if (out_len) *out_len = 0u;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(f, &size) || size.QuadPart <= 0 || size.QuadPart > (8 * 1024 * 1024)) {
        CloseHandle(f);
        return NULL;
    }
    size_t n = (size_t)size.QuadPart;
    char *raw = (char *)malloc(n + 2u);
    if (!raw) {
        CloseHandle(f);
        return NULL;
    }
    size_t got = 0u;
    while (got < n) {
        DWORD chunk = 0;
        DWORD want = (DWORD)((n - got > 0x40000000u) ? 0x40000000u : (n - got));
        if (!ReadFile(f, raw + got, want, &chunk, NULL) || chunk == 0u) break;
        got += chunk;
    }
    CloseHandle(f);
    raw[got] = 0;
    raw[got + 1u] = 0;

    // UTF-16LE/BE BOM -> UTF-8.
    if (got >= 2u && (((unsigned char)raw[0] == 0xFFu && (unsigned char)raw[1] == 0xFEu) ||
                      ((unsigned char)raw[0] == 0xFEu && (unsigned char)raw[1] == 0xFFu))) {
        bool big_endian = (unsigned char)raw[0] == 0xFEu;
        size_t units = (got - 2u) / 2u;
        wchar_t *w = (wchar_t *)malloc((units + 1u) * sizeof(wchar_t));
        if (!w) {
            free(raw);
            return NULL;
        }
        memcpy(w, raw + 2u, units * sizeof(wchar_t));
        if (big_endian) {
            for (size_t i = 0u; i < units; i++) {
                wchar_t c = w[i];
                w[i] = (wchar_t)((c >> 8) | (c << 8));
            }
        }
        w[units] = 0;
        char *u = sb_utf8_from_wide(w);
        free(w);
        free(raw);
        if (!u) return NULL;
        if (out_len) *out_len = strlen(u);
        return u;
    }

    size_t off = 0u;
    if (got >= 3u && (unsigned char)raw[0] == 0xEFu && (unsigned char)raw[1] == 0xBBu && (unsigned char)raw[2] == 0xBFu) off = 3u;
    char *text = (char *)malloc(got - off + 1u);
    if (!text) {
        free(raw);
        return NULL;
    }
    memcpy(text, raw + off, got - off);
    text[got - off] = 0;
    free(raw);

    // Validate UTF-8; fall back to the active code page for older ANSI vCards.
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0)) {
        int wn = MultiByteToWideChar(CP_ACP, 0, text, -1, NULL, 0);
        if (wn > 0) {
            wchar_t *w = (wchar_t *)malloc((size_t)wn * sizeof(wchar_t));
            if (w && MultiByteToWideChar(CP_ACP, 0, text, -1, w, wn) == wn) {
                char *u = sb_utf8_from_wide(w);
                if (u) {
                    free(text);
                    free(w);
                    if (out_len) *out_len = strlen(u);
                    return u;
                }
            }
            free(w);
        }
    }
    if (out_len) *out_len = strlen(text);
    return text;
}

// ---------------------------------------------------------------------------------------------
// Minimal, tolerant Windows Contacts XML reader (no external entities, no document mutation).
// ---------------------------------------------------------------------------------------------

static bool sb_xml_local_eq(const char *name, size_t n, const char *local) {
    const char *colon = (const char *)memchr(name, ':', n);
    const char *start = colon ? colon + 1 : name;
    size_t m = n - (size_t)(start - name);
    size_t want = strlen(local);
    return m == want && memcmp(start, local, want) == 0;
}

// Finds the next opening or closing tag whose local name is local; returns the position just after
// its '>' and, when tag_start is non-NULL, the '<' that starts it.
static const char *sb_xml_find_tag(const char *from, const char *end, const char *local, bool closing, const char **tag_start) {
    const char *p = from;
    while (p && p < end) {
        const char *lt = (const char *)memchr(p, '<', (size_t)(end - p));
        if (!lt) return NULL;
        if (lt + 1 >= end) return NULL;
        if (lt[1] == '!' || lt[1] == '?') {
            const char *gt = (const char *)memchr(lt, '>', (size_t)(end - lt));
            if (!gt) return NULL;
            p = gt + 1;
            continue;
        }
        bool is_close = lt[1] == '/';
        const char *q = lt + (is_close ? 2 : 1);
        const char *name = q;
        while (q < end && *q && *q != '>' && *q != '/' && !isspace((unsigned char)*q)) q++;
        const char *gt = (const char *)memchr(q, '>', (size_t)(end - q));
        if (!gt) return NULL;
        if (is_close == closing && sb_xml_local_eq(name, (size_t)(q - name), local)) {
            if (tag_start) *tag_start = lt;
            return gt + 1;
        }
        p = gt + 1;
    }
    return NULL;
}

// Returns the body between <local> and </local>; body_end is the '<' of the closing tag.
static const char *sb_xml_block(const char *from, const char *end, const char *local, const char **body_end) {
    const char *open_start = NULL;
    const char *body = sb_xml_find_tag(from, end, local, false, &open_start);
    if (!body) return NULL;
    const char *close_start = NULL;
    if (!sb_xml_find_tag(body, end, local, true, &close_start)) return NULL;
    if (body_end) *body_end = close_start;
    return body;
}

static void sb_entity_append(SbOut *o, const char *ent, size_t n) {
    if (n == 0u) return;
    if (ent[0] == '#') {
        unsigned long cp = 0;
        if (n > 2u && (ent[1] == 'x' || ent[1] == 'X')) {
            for (size_t i = 2u; i < n; i++) {
                char c = ent[i];
                unsigned d;
                if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
                else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
                else return;
                if (cp > 0x10FFFFu / 16u) return;
                cp = cp * 16u + d;
            }
        } else {
            for (size_t i = 1u; i < n; i++) {
                char c = ent[i];
                if (c < '0' || c > '9') return;
                if (cp > 0x10FFFFu / 10u) return;
                cp = cp * 10u + (unsigned)(c - '0');
            }
        }
        if (cp == 0u || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return;
        char u[4];
        size_t un = 0u;
        if (cp < 0x80u) { u[0] = (char)cp; un = 1u; }
        else if (cp < 0x800u) { u[0] = (char)(0xC0u | (cp >> 6)); u[1] = (char)(0x80u | (cp & 0x3Fu)); un = 2u; }
        else if (cp < 0x10000u) { u[0] = (char)(0xE0u | (cp >> 12)); u[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu)); u[2] = (char)(0x80u | (cp & 0x3Fu)); un = 3u; }
        else { u[0] = (char)(0xF0u | (cp >> 18)); u[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu)); u[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu)); u[3] = (char)(0x80u | (cp & 0x3Fu)); un = 4u; }
        sb_out_bytes(o, u, un);
        return;
    }
    if (n == 3u && memcmp(ent, "amp", 3u) == 0) sb_out_byte(o, '&');
    else if (n == 2u && memcmp(ent, "lt", 2u) == 0) sb_out_byte(o, '<');
    else if (n == 2u && memcmp(ent, "gt", 2u) == 0) sb_out_byte(o, '>');
    else if (n == 4u && memcmp(ent, "quot", 4u) == 0) sb_out_byte(o, '"');
    else if (n == 4u && memcmp(ent, "apos", 4u) == 0) sb_out_byte(o, '\'');
}

static char *sb_xml_text_range(const char *from, const char *end) {
    SbOut o;
    sb_out_init(&o);
    const char *p = from;
    bool pending_space = false;
    while (p < end) {
        if (*p == '<') {
            const char *gt = (const char *)memchr(p, '>', (size_t)(end - p));
            if (!gt) break;
            p = gt + 1;
            continue;
        }
        if (*p == '&') {
            const char *semi = (const char *)memchr(p, ';', (size_t)(end - p));
            if (semi) {
                sb_entity_append(&o, p + 1, (size_t)(semi - p - 1u));
                p = semi + 1;
                continue;
            }
        }
        unsigned char c = (unsigned char)*p;
        if (pending_space && c > ' ' && !isspace(c)) {
            sb_out_byte(&o, ' ');
            pending_space = false;
        }
        if (isspace(c)) {
            if (o.n > 0u) pending_space = true;
        } else {
            sb_out_byte(&o, (char)c);
            pending_space = false;
        }
        p++;
    }
    return o.p ? o.p : NULL;
}

static char *sb_xml_text_in(const char *from, const char *end, const char *local) {
    const char *body_end = NULL;
    const char *body = sb_xml_block(from, end, local, &body_end);
    if (!body) return NULL;
    return sb_xml_text_range(body, body_end);
}

static void sb_copy_text(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    dst[0] = 0;
    if (!src) return;
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1u;
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void sb_lower_ascii(char *s) {
    if (!s) return;
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a');
    }
}

static void sb_parse_birthday_text(const char *v, int *year, int *month, int *day) {
    *year = 0;
    *month = 0;
    *day = 0;
    if (!v) return;
    int digits[16];
    int n = 0;
    for (const char *p = v; *p && n < 16; p++) {
        if (*p >= '0' && *p <= '9') digits[n++] = *p - '0';
        else if (*p == 'T') break;
    }
    if (n >= 8) {
        *year = digits[0] * 1000 + digits[1] * 100 + digits[2] * 10 + digits[3];
        *month = digits[4] * 10 + digits[5];
        *day = digits[6] * 10 + digits[7];
    } else if (n >= 4) {
        *month = digits[0] * 10 + digits[1];
        *day = digits[2] * 10 + digits[3];
    }
    if (*month < 1 || *month > 12 || *day < 1 || *day > 31) {
        *year = 0; *month = 0; *day = 0;
    }
}

typedef struct {
    char label[64];
    char value[SB_CONTACTS_FIELD_MAX];
} SbField;

typedef struct {
    char fn[512];
    char given[256];
    char family[256];
    char nick[256];
    char org[512];
    char title[256];
    int  year;
    int  month;
    int  day;
    SbField *emails;
    SbField *phones;
    SbField *addresses;
    int n_emails;
    int n_phones;
    int n_addresses;
} SbCard;

static void sb_card_reset(SbCard *c) {
    memset(c->fn, 0, sizeof(c->fn));
    memset(c->given, 0, sizeof(c->given));
    memset(c->family, 0, sizeof(c->family));
    memset(c->nick, 0, sizeof(c->nick));
    memset(c->org, 0, sizeof(c->org));
    memset(c->title, 0, sizeof(c->title));
    c->year = 0;
    c->month = 0;
    c->day = 0;
    c->n_emails = 0;
    c->n_phones = 0;
    c->n_addresses = 0;
    if (c->emails) memset(c->emails, 0, SB_CONTACTS_MAX_FIELDS * sizeof(SbField));
    if (c->phones) memset(c->phones, 0, SB_CONTACTS_MAX_FIELDS * sizeof(SbField));
    if (c->addresses) memset(c->addresses, 0, SB_CONTACTS_MAX_FIELDS * sizeof(SbField));
}

static void sb_out_contact(SbOut *out, const SbCard *c, const wchar_t *path, int card_index, bool vcard) {
    if (out->overflow || out->n > SB_CONTACTS_MAX_BYTES - 8192u) return;
    char *open_path = sb_utf8_from_wide(path);
    if (!open_path) return;

    sb_out_cstr(out, "C\t");
    sb_out_tsv(out, open_path);
    if (vcard && card_index > 0) {
        char suffix[24];
        snprintf(suffix, sizeof(suffix), "#%d", card_index + 1);
        sb_out_cstr(out, suffix);
    }
    sb_out_cstr(out, "\t");
    sb_out_tsv(out, c->fn);
    sb_out_cstr(out, "\t");
    sb_out_tsv(out, c->given);
    sb_out_cstr(out, "\t");
    sb_out_tsv(out, c->family);
    sb_out_cstr(out, "\t");
    sb_out_tsv(out, c->nick);
    sb_out_cstr(out, "\t");
    sb_out_tsv(out, c->org);
    sb_out_cstr(out, "\t");
    sb_out_tsv(out, c->title);
    char nums[96];
    snprintf(nums, sizeof(nums), "\t%d\t%d\t%d\t", c->year, c->month, c->day);
    sb_out_cstr(out, nums);
    sb_out_tsv(out, open_path);
    sb_out_cstr(out, "\n");

    for (int i = 0; i < c->n_emails; i++) {
        sb_out_cstr(out, "E\t");
        sb_out_tsv(out, c->emails[i].label);
        sb_out_cstr(out, "\t");
        sb_out_tsv(out, c->emails[i].value);
        sb_out_cstr(out, "\n");
    }
    for (int i = 0; i < c->n_phones; i++) {
        sb_out_cstr(out, "P\t");
        sb_out_tsv(out, c->phones[i].label);
        sb_out_cstr(out, "\t");
        sb_out_tsv(out, c->phones[i].value);
        sb_out_cstr(out, "\n");
    }
    for (int i = 0; i < c->n_addresses; i++) {
        sb_out_cstr(out, "A\t");
        sb_out_tsv(out, c->addresses[i].label);
        sb_out_cstr(out, "\t");
        sb_out_tsv(out, c->addresses[i].value);
        sb_out_cstr(out, "\n");
    }
    free(open_path);
}

static void sb_add_field(SbField *fields, int *count, const char *label, const char *value) {
    if (!fields || !count || *count >= (int)SB_CONTACTS_MAX_FIELDS || !value || !value[0]) return;
    SbField *f = &fields[*count];
    sb_copy_text(f->label, sizeof(f->label), label ? label : "");
    sb_copy_text(f->value, sizeof(f->value), value);
    (*count)++;
}

static void sb_contact_from_xml(const char *doc, const wchar_t *path, SbOut *out) {
    size_t len = strlen(doc);
    const char *end = doc + len;
    SbCard *c = (SbCard *)calloc(1u, sizeof(SbCard));
    if (!c) return;
    c->emails = (SbField *)calloc(SB_CONTACTS_MAX_FIELDS, sizeof(SbField));
    c->phones = (SbField *)calloc(SB_CONTACTS_MAX_FIELDS, sizeof(SbField));
    c->addresses = (SbField *)calloc(SB_CONTACTS_MAX_FIELDS, sizeof(SbField));
    if (!c->emails || !c->phones || !c->addresses) {
        free(c->emails);
        free(c->phones);
        free(c->addresses);
        free(c);
        return;
    }

    char *v = sb_xml_text_in(doc, end, "FormattedName");
    sb_copy_text(c->fn, sizeof(c->fn), v);
    free(v);
    v = sb_xml_text_in(doc, end, "GivenName");
    sb_copy_text(c->given, sizeof(c->given), v);
    free(v);
    v = sb_xml_text_in(doc, end, "FamilyName");
    sb_copy_text(c->family, sizeof(c->family), v);
    free(v);
    v = sb_xml_text_in(doc, end, "Nickname");
    sb_copy_text(c->nick, sizeof(c->nick), v);
    free(v);

    const char *org_end = NULL;
    const char *org = sb_xml_block(doc, end, "Organization", &org_end);
    if (org) {
        v = sb_xml_text_in(org, org_end, "Name");
        sb_copy_text(c->org, sizeof(c->org), v);
        free(v);
        v = sb_xml_text_in(org, org_end, "Title");
        sb_copy_text(c->title, sizeof(c->title), v);
        free(v);
    }

    const char *cur = doc;
    const char *body = NULL;
    const char *close_start = NULL;
    while ((body = sb_xml_block(cur, end, "EmailAddress", &close_start)) != NULL) {
        v = sb_xml_text_in(body, close_start, "Address");
        char *typ = sb_xml_text_in(body, close_start, "Label");
        if (!typ) typ = sb_xml_text_in(body, close_start, "Type");
        char label[64];
        sb_copy_text(label, sizeof(label), typ ? typ : "");
        sb_lower_ascii(label);
        if (!label[0] || strcmp(label, "smtp") == 0) sb_copy_text(label, sizeof(label), "email");
        sb_add_field(c->emails, &c->n_emails, label, v);
        free(v);
        free(typ);
        cur = close_start;
    }

    cur = doc;
    while ((body = sb_xml_block(cur, end, "PhoneNumber", &close_start)) != NULL) {
        v = sb_xml_text_in(body, close_start, "Number");
        char *typ = sb_xml_text_in(body, close_start, "Type");
        char label[64];
        sb_copy_text(label, sizeof(label), typ ? typ : "");
        sb_lower_ascii(label);
        if (strcmp(label, "cell") == 0) sb_copy_text(label, sizeof(label), "mobile");
        sb_add_field(c->phones, &c->n_phones, label, v);
        free(v);
        free(typ);
        cur = close_start;
    }

    cur = doc;
    while ((body = sb_xml_block(cur, end, "PhysicalAddress", &close_start)) != NULL) {
        char *typ = sb_xml_text_in(body, close_start, "Type");
        char *street = sb_xml_text_in(body, close_start, "Street");
        char *city = sb_xml_text_in(body, close_start, "City");
        char *state = sb_xml_text_in(body, close_start, "State");
        char *postal = sb_xml_text_in(body, close_start, "PostalCode");
        char *country = sb_xml_text_in(body, close_start, "Country");
        SbOut addr;
        sb_out_init(&addr);
        if (street && street[0]) sb_out_cstr(&addr, street);
        if ((city && city[0]) || (state && state[0]) || (postal && postal[0])) {
            if (addr.n > 0u) sb_out_byte(&addr, '\n');
            if (city && city[0]) sb_out_cstr(&addr, city);
            if (state && state[0]) { if (city && city[0]) sb_out_cstr(&addr, ", "); sb_out_cstr(&addr, state); }
            if (postal && postal[0]) { if (addr.n > 0u) sb_out_byte(&addr, ' '); sb_out_cstr(&addr, postal); }
        }
        if (country && country[0]) {
            if (addr.n > 0u) sb_out_byte(&addr, '\n');
            sb_out_cstr(&addr, country);
        }
        char label[64];
        sb_copy_text(label, sizeof(label), typ ? typ : "");
        sb_lower_ascii(label);
        if (!label[0]) sb_copy_text(label, sizeof(label), "address");
        sb_add_field(c->addresses, &c->n_addresses, label, addr.p ? addr.p : "");
        free(addr.p);
        free(typ);
        free(street);
        free(city);
        free(state);
        free(postal);
        free(country);
        cur = close_start;
    }

    v = sb_xml_text_in(doc, end, "Birthday");
    sb_parse_birthday_text(v, &c->year, &c->month, &c->day);
    free(v);

    sb_out_contact(out, c, path, 0, false);
    free(c->emails);
    free(c->phones);
    free(c->addresses);
    free(c);
}

// ---------------------------------------------------------------------------------------------
// vCard 2.1/3.0 reader (unfolds continuation lines; collects N/FN/ORG/TITLE/NICKNAME/EMAIL/TEL/ADR/BDAY).
// ---------------------------------------------------------------------------------------------

static bool sb_vcard_next_line(const char **cursor, SbOut *line) {
    line->n = 0;
    line->overflow = false;
    if (line->p) line->p[0] = 0;
    const char *p = *cursor;
    if (!p || !*p) return false;
    for (;;) {
        const char *start = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        if (p > start) {
            sb_out_bytes(line, start, (size_t)(p - start));
        }
        if (*p == '\r') p++;
        if (*p == '\n') p++;
        if (*p == ' ' || *p == '\t') {
            p++;
            continue;
        }
        break;
    }
    *cursor = p;
    return true;
}

static void sb_vcard_unescape(const char *s, char *dst, size_t cap) {
    if (!dst || cap == 0u) return;
    size_t o = 0u;
    for (const char *p = s; p && *p && o + 1u < cap; p++) {
        if (*p == '\\' && p[1]) {
            char c = p[1];
            if (c == 'n' || c == 'N') dst[o++] = '\n';
            else if (c == 'r' || c == 'R') dst[o++] = '\r';
            else if (c == ',') dst[o++] = ',';
            else if (c == ';') dst[o++] = ';';
            else if (c == ':') dst[o++] = ':';
            else dst[o++] = c;
            p++;
        } else {
            dst[o++] = *p;
        }
    }
    dst[o] = 0;
}

static int sb_vcard_split(const char *s, char out[][SB_CONTACTS_FIELD_MAX], int max) {
    int n = 0;
    size_t o = 0u;
    char *cur = out && max > 0 ? out[0] : NULL;
    if (!cur) return 0;
    cur[0] = 0;
    for (const char *p = s; p && *p; p++) {
        if (*p == '\\' && p[1]) {
            char c = p[1];
            char decoded = (c == 'n' || c == 'N') ? '\n' : c;
            if (o + 1u < SB_CONTACTS_FIELD_MAX) cur[o++] = decoded;
            p++;
        } else if (*p == ';') {
            cur[o] = 0;
            n++;
            if (n >= max) break;
            cur = out[n];
            o = 0u;
            cur[0] = 0;
        } else {
            if (o + 1u < SB_CONTACTS_FIELD_MAX) cur[o++] = *p;
        }
    }
    if (n < max) {
        cur[o] = 0;
        n++;
    }
    return n;
}

static void sb_vcard_label(const char *params, const char *fallback, char *out, size_t cap) {
    sb_copy_text(out, cap, fallback ? fallback : "");
    if (!params) return;
    const char *type = NULL;
    for (const char *p = params; *p; p++) {
        if ((p == params || p[-1] == ';' || p[-1] == ',') &&
            (p[0] == 'T' || p[0] == 't') && (p[1] == 'Y' || p[1] == 'y') &&
            (p[2] == 'P' || p[2] == 'p') && (p[3] == 'E' || p[3] == 'e') && p[4] == '=') {
            type = p + 5;
            break;
        }
    }
    if (!type) return;
    char tmp[64];
    size_t o = 0u;
    if (*type == '"') type++;
    while (type[o] && type[o] != ';' && type[o] != ',' && type[o] != '"' && o + 1u < sizeof(tmp)) {
        tmp[o] = type[o];
        o++;
    }
    tmp[o] = 0;
    sb_lower_ascii(tmp);
    if (!tmp[0] || strcmp(tmp, "internet") == 0 || strcmp(tmp, "pref") == 0) return;
    if (strcmp(tmp, "cell") == 0) sb_copy_text(out, cap, "mobile");
    else sb_copy_text(out, cap, tmp);
}

static void sb_vcard_parse(const char *text, const wchar_t *path, SbOut *out) {
    SbCard *c = (SbCard *)calloc(1u, sizeof(SbCard));
    if (!c) return;
    c->emails = (SbField *)calloc(SB_CONTACTS_MAX_FIELDS, sizeof(SbField));
    c->phones = (SbField *)calloc(SB_CONTACTS_MAX_FIELDS, sizeof(SbField));
    c->addresses = (SbField *)calloc(SB_CONTACTS_MAX_FIELDS, sizeof(SbField));
    if (!c->emails || !c->phones || !c->addresses) {
        free(c->emails);
        free(c->phones);
        free(c->addresses);
        free(c);
        return;
    }
    SbOut line;
    sb_out_init(&line);
    const char *p = text;
    bool in_card = false;
    int cards = 0;
    while (sb_vcard_next_line(&p, &line)) {
        if (line.overflow) continue;
        char *s = line.p;
        if (!s) continue;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) continue;
        if (_stricmp(s, "BEGIN:VCARD") == 0) {
            sb_card_reset(c);
            in_card = true;
            continue;
        }
        if (_stricmp(s, "END:VCARD") == 0) {
            if (in_card) {
                sb_out_contact(out, c, path, cards, true);
                cards++;
            }
            in_card = false;
            continue;
        }
        if (!in_card) continue;
        char *colon = strchr(s, ':');
        if (!colon) continue;
        char head[256];
        size_t head_n = (size_t)(colon - s);
        if (head_n >= sizeof(head)) head_n = sizeof(head) - 1u;
        memcpy(head, s, head_n);
        head[head_n] = 0;
        char *params = strchr(head, ';');
        if (params) {
            *params = 0;
            params++;
        }
        char *name = head;
        char *dot = strrchr(name, '.');
        if (dot) name = dot + 1;

        char *value = colon + 1;
        char decoded[SB_CONTACTS_FIELD_MAX];
        sb_vcard_unescape(value, decoded, sizeof(decoded));

        if (_stricmp(name, "FN") == 0) {
            sb_copy_text(c->fn, sizeof(c->fn), decoded);
        } else if (_stricmp(name, "N") == 0) {
            char parts[5][SB_CONTACTS_FIELD_MAX];
            int n = sb_vcard_split(value, parts, 5);
            if (n > 0) sb_copy_text(c->family, sizeof(c->family), parts[0]);
            if (n > 1) sb_copy_text(c->given, sizeof(c->given), parts[1]);
        } else if (_stricmp(name, "NICKNAME") == 0) {
            sb_copy_text(c->nick, sizeof(c->nick), decoded);
        } else if (_stricmp(name, "ORG") == 0) {
            char parts[4][SB_CONTACTS_FIELD_MAX];
            int n = sb_vcard_split(value, parts, 4);
            if (n > 0) sb_copy_text(c->org, sizeof(c->org), parts[0]);
        } else if (_stricmp(name, "TITLE") == 0) {
            sb_copy_text(c->title, sizeof(c->title), decoded);
        } else if (_stricmp(name, "EMAIL") == 0) {
            char label[64];
            sb_vcard_label(params, "email", label, sizeof(label));
            sb_add_field(c->emails, &c->n_emails, label, decoded);
        } else if (_stricmp(name, "TEL") == 0) {
            char label[64];
            sb_vcard_label(params, "phone", label, sizeof(label));
            sb_add_field(c->phones, &c->n_phones, label, decoded);
        } else if (_stricmp(name, "ADR") == 0) {
            char parts[7][SB_CONTACTS_FIELD_MAX];
            int n = sb_vcard_split(value, parts, 7);
            char label[64];
            sb_vcard_label(params, "address", label, sizeof(label));
            SbOut addr;
            sb_out_init(&addr);
            const char *street = n > 2 ? parts[2] : "";
            const char *city = n > 3 ? parts[3] : "";
            const char *state = n > 4 ? parts[4] : "";
            const char *postal = n > 5 ? parts[5] : "";
            const char *country = n > 6 ? parts[6] : "";
            if (street[0]) sb_out_cstr(&addr, street);
            if (city[0] || state[0] || postal[0]) {
                if (addr.n > 0u) sb_out_byte(&addr, '\n');
                if (city[0]) sb_out_cstr(&addr, city);
                if (state[0]) { if (city[0]) sb_out_cstr(&addr, ", "); sb_out_cstr(&addr, state); }
                if (postal[0]) { if (addr.n > 0u) sb_out_byte(&addr, ' '); sb_out_cstr(&addr, postal); }
            }
            if (country[0]) {
                if (addr.n > 0u) sb_out_byte(&addr, '\n');
                sb_out_cstr(&addr, country);
            }
            sb_add_field(c->addresses, &c->n_addresses, label, addr.p ? addr.p : "");
            free(addr.p);
        } else if (_stricmp(name, "BDAY") == 0) {
            sb_parse_birthday_text(decoded, &c->year, &c->month, &c->day);
        }
    }
    if (in_card) sb_out_contact(out, c, path, cards, true);
    free(line.p);
    free(c->emails);
    free(c->phones);
    free(c->addresses);
    free(c);
}

// ---------------------------------------------------------------------------------------------
// Contacts folder enumeration
// ---------------------------------------------------------------------------------------------

typedef struct {
    wchar_t **paths;
    size_t    n;
    size_t    cap;
} SbPaths;

static void sb_paths_free(SbPaths *v) {
    if (!v) return;
    for (size_t i = 0u; i < v->n; i++) free(v->paths[i]);
    free(v->paths);
    v->paths = NULL;
    v->n = 0u;
    v->cap = 0u;
}

static bool sb_paths_push(SbPaths *v, const wchar_t *path) {
    if (v->n == v->cap) {
        size_t cap = v->cap ? v->cap * 2u : 32u;
        wchar_t **p = (wchar_t **)realloc(v->paths, cap * sizeof(wchar_t *));
        if (!p) return false;
        v->paths = p;
        v->cap = cap;
    }
    size_t n = wcslen(path);
    wchar_t *copy = (wchar_t *)malloc((n + 1u) * sizeof(wchar_t));
    if (!copy) return false;
    memcpy(copy, path, (n + 1u) * sizeof(wchar_t));
    v->paths[v->n++] = copy;
    return true;
}

static bool sb_is_vcard_path(const wchar_t *name) {
    size_t n = wcslen(name);
    return n > 4u && _wcsicmp(name + n - 4u, L".vcf") == 0;
}

static bool sb_is_contact_path(const wchar_t *name) {
    size_t n = wcslen(name);
    return n > 8u && _wcsicmp(name + n - 8u, L".contact") == 0;
}

static int __cdecl sb_path_cmp(const void *a, const void *b) {
    return _wcsicmp(*(const wchar_t *const *)a, *(const wchar_t *const *)b);
}

static bool sb_contacts_dir(wchar_t *out, size_t cap) {
    if (!out || cap == 0u) return false;
    out[0] = 0;
    const wchar_t *override = _wgetenv(L"ORLOK_CONTACTS_DIR");
    if (!override || !override[0]) override = _wgetenv(L"SWITCHBLADE_CONTACTS_DIR");
    if (override && override[0]) {
        if (wcslen(override) >= cap) return false;
        wcscpy(out, override);
        return true;
    }
    PWSTR known = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Contacts, KF_FLAG_DEFAULT, NULL, &known)) && known) {
        bool ok = wcslen(known) < cap;
        if (ok) wcscpy(out, known);
        CoTaskMemFree(known);
        if (ok) return true;
    }
    wchar_t profile[SB_CONTACTS_PATH_MAX];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", profile, (DWORD)(sizeof(profile) / sizeof(profile[0])));
    if (n > 0u && n < (DWORD)(sizeof(profile) / sizeof(profile[0]))) {
        if (swprintf(out, cap, L"%ls\\Contacts", profile) < 0) out[0] = 0;
        return out[0] != 0;
    }
    return false;
}

static bool sb_enum_contacts(const wchar_t *dir, SbPaths *paths) {
    wchar_t pattern[SB_CONTACTS_PATH_MAX];
    if (swprintf(pattern, SB_CONTACTS_PATH_MAX, L"%ls\\*", dir) < 0) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (!sb_is_vcard_path(fd.cFileName) && !sb_is_contact_path(fd.cFileName)) continue;
        wchar_t full[SB_CONTACTS_PATH_MAX];
        if (swprintf(full, SB_CONTACTS_PATH_MAX, L"%ls\\%ls", dir, fd.cFileName) < 0) continue;
        if (!sb_paths_push(paths, full)) break;
        if (paths->n >= SB_CONTACTS_MAX_FILES) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (paths->n > 1u) qsort(paths->paths, paths->n, sizeof(wchar_t *), sb_path_cmp);
    return true;
}

// ---------------------------------------------------------------------------------------------
// Last-wins slot + worker
// ---------------------------------------------------------------------------------------------

static SRWLOCK g_contacts_lock = SRWLOCK_INIT;
static char    g_contacts_buf[SB_CONTACTS_MAX_BYTES];
static size_t  g_contacts_len = 0u;
static volatile LONG g_contacts_busy = 0;

static size_t sb_utf8_floor(const char *bytes, size_t len, size_t max_len) {
    if (max_len >= len) return len;
    size_t n = max_len;
    while (n > 0u && (((unsigned char)bytes[n]) & 0xC0u) == 0x80u) n--;
    return n;
}

static size_t sb_utf8_floor_rows(const char *bytes, size_t len, size_t max_len) {
    size_t n = sb_utf8_floor(bytes, len, max_len);
    if (n < len) {
        size_t nl = n;
        while (nl > 0u && bytes[nl - 1u] != '\n') nl--;
        if (nl > 0u) n = nl;
    }
    return n;
}

static void sb_contacts_store(const char *payload, size_t len) {
    if (!payload || len == 0u || len >= sizeof(g_contacts_buf)) return;
    AcquireSRWLockExclusive(&g_contacts_lock);
    memcpy(g_contacts_buf, payload, len);
    g_contacts_buf[len] = 0;
    g_contacts_len = len;
    ReleaseSRWLockExclusive(&g_contacts_lock);
}

static unsigned __stdcall sb_contacts_thread(void *arg) {
    uint64_t host = (uint64_t)(uintptr_t)arg;
    SbOut out;
    sb_out_init(&out);

    wchar_t dir[SB_CONTACTS_PATH_MAX];
    bool known = sb_contacts_dir(dir, sizeof(dir) / sizeof(dir[0]));
    bool have_dir = false;
    bool denied = false;
    if (known) {
        DWORD attrs = GetFileAttributesW(dir);
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
            have_dir = true;
        }
    }
    if (!have_dir) {
        sb_out_cstr(&out, "STATUS\tunsupported\n");
    } else {
        SbPaths paths = {0};
        if (!sb_enum_contacts(dir, &paths)) {
            denied = (GetLastError() == ERROR_ACCESS_DENIED);
            if (!denied) {
                sb_out_cstr(&out, "STATUS\tunsupported\n");
            }
        }
        if (!denied && !out.overflow && out.n == 0u) {
            sb_out_cstr(&out, "STATUS\tok\n");
            for (size_t i = 0u; i < paths.n && !out.overflow; i++) {
                size_t text_len = 0u;
                char *text = sb_read_text_file(paths.paths[i], &text_len);
                if (!text || text_len == 0u) {
                    free(text);
                    continue;
                }
                if (sb_is_contact_path(paths.paths[i])) sb_contact_from_xml(text, paths.paths[i], &out);
                else sb_vcard_parse(text, paths.paths[i], &out);
                free(text);
            }
        }
        if (denied) {
            out.n = 0u;
            if (out.p) out.p[0] = 0;
            out.overflow = false;
            sb_out_cstr(&out, "STATUS\tdenied\n");
        }
        sb_paths_free(&paths);
    }

    if (!out.p) sb_out_cstr(&out, "STATUS\tunsupported\n");
    if (out.p && out.n > 0u) sb_contacts_store(out.p, out.n);
    free(out.p);
    InterlockedExchange(&g_contacts_busy, 0);
    switchblade_win_post_menu(host, SWITCHBLADE_MENU_CONTACTS_READY);
    return 0u;
}

uint64_t switchblade_mac_contacts_request(uint64_t host, uint64_t ask_perm) {
    (void)ask_perm;
    if (InterlockedCompareExchange(&g_contacts_busy, 1, 0) != 0) return 1u;
    uintptr_t th = _beginthreadex(NULL, 0u, sb_contacts_thread, (void *)(uintptr_t)host, 0u, NULL);
    if (!th) {
        InterlockedExchange(&g_contacts_busy, 0);
        return 0u;
    }
    CloseHandle((HANDLE)th);
    return 1u;
}

uint64_t switchblade_mac_contacts_read(uint64_t host, uint8_t *buf, uint64_t cap) {
    (void)host;
    if (!buf || cap == 0u) return 0u;
    uint64_t got = 0u;
    AcquireSRWLockShared(&g_contacts_lock);
    size_t n = sb_utf8_floor_rows(g_contacts_buf, g_contacts_len, (size_t)cap);
    if (n > 0u) {
        memcpy(buf, g_contacts_buf, n);
        got = (uint64_t)n;
    }
    ReleaseSRWLockShared(&g_contacts_lock);
    return got;
}

// The Windows "Contacts settings" action opens the real Contacts known folder, which is where this
// slice reads vCards and contact cards from (and follows a redirected library).
uint64_t switchblade_mac_open_contacts_settings(void) {
    static const wchar_t uri[] = L"shell:Contacts";
    HINSTANCE rc = ShellExecuteW(NULL, L"open", uri, NULL, NULL, SW_SHOWNORMAL);
    return ((INT_PTR)rc > 32) ? 1u : 0u;
}
