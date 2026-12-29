// Linux Dictionary + Thesaurus + Etymology engine:
// 30-day offline disk cache (~/.cache/switchblade/dict/<slug>.tsv) + safe waitpid-reaped curl
// (dictionaryapi.dev + Datamuse ml + en.wiktionary.org extracts for etymology) -> DICT_V1 TSV.
#define _GNU_SOURCE
#include "gui2_linux.h"
#include "brand.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

static void dict_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void dict_trim_clean(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    size_t i = 0, o = 0;
    bool prev_sp = true;
    while (i < len) {
        unsigned char c = (unsigned char)s[i++];
        if (c == '\t' || c == '\r' || c == '\n' || c < 0x20u || c == 0x7Fu) c = ' ';
        if (c == ' ') {
            if (!prev_sp) { s[o++] = ' '; prev_sp = true; }
        } else {
            s[o++] = (char)c;
            prev_sp = false;
        }
    }
    while (o > 0 && s[o - 1] == ' ') o--;
    s[o] = 0;
}

static const char *dict_json_find_key(const char *json, const char *key) {
    if (!json || !key) return NULL;
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t plen = strlen(pat);
    const char *p = json;
    while ((p = strstr(p, pat)) != NULL) {
        const char *q = p + plen;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
        if (*q == ':') {
            q++;
            while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
            return q;
        }
        p += plen;
    }
    return NULL;
}

static size_t dict_utf8_encode(uint32_t cp, char *out, size_t rem) {
    if (cp == 0u || (cp >= 0xD800u && cp <= 0xDFFFu)) return 0;
    if (cp < 0x80u && rem >= 1) { out[0] = (char)cp; return 1; }
    if (cp < 0x800u && rem >= 2) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u && rem >= 3) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    if (cp <= 0x10FFFFu && rem >= 4) {
        out[0] = (char)(0xF0u | (cp >> 18));
        out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        return 4;
    }
    return 0;
}

static int dict_hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool dict_json_str(const char *json, const char *key, char *out, size_t cap) {
    if (!out || cap == 0) return false;
    out[0] = 0;
    const char *v = dict_json_find_key(json, key);
    if (!v || *v != '"') return false;
    v++;
    size_t o = 0;
    while (*v && *v != '"' && o + 4 < cap) {
        if (*v == '\\' && v[1]) {
            v++;
            if (*v == 'n' || *v == 'r' || *v == 't') { out[o++] = ' '; v++; }
            else if (*v == 'u' && v[1] && v[2] && v[3] && v[4]) {
                int h0 = dict_hex_val(v[1]), h1 = dict_hex_val(v[2]), h2 = dict_hex_val(v[3]), h3 = dict_hex_val(v[4]);
                if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                    uint32_t cp = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                    v += 5;
                    if (cp == 0u || (cp >= 0xDC00u && cp <= 0xDFFFu)) {
                        out[0] = 0;
                        return false;
                    }
                    if (cp >= 0xD800u && cp <= 0xDBFFu) {
                        if (v[0] != '\\' || v[1] != 'u' || !v[2] || !v[3] || !v[4] || !v[5]) {
                            out[0] = 0;
                            return false;
                        }
                        int l0 = dict_hex_val(v[2]), l1 = dict_hex_val(v[3]), l2 = dict_hex_val(v[4]), l3 = dict_hex_val(v[5]);
                        if (l0 < 0 || l1 < 0 || l2 < 0 || l3 < 0) {
                            out[0] = 0;
                            return false;
                        }
                        uint32_t lo = (uint32_t)((l0 << 12) | (l1 << 8) | (l2 << 4) | l3);
                        if (lo < 0xDC00u || lo > 0xDFFFu) {
                            out[0] = 0;
                            return false;
                        }
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                        v += 6;
                    }
                    o += dict_utf8_encode(cp, out + o, cap - 1 - o);
                } else { v++; }
            } else { out[o++] = *v++; }
        } else {
            out[o++] = *v++;
        }
    }
    out[o] = 0;
    dict_trim_clean(out);
    return out[0] != 0;
}

static pthread_mutex_t g_ldict_mu = PTHREAD_MUTEX_INITIALIZER;
static char            g_ldict_tsv[65536];
static size_t          g_ldict_len = 0;
static uint64_t        g_ldict_seq = 0;

static bool ldict_sanitize_word(const uint8_t *q, uint64_t len, char *out, size_t cap, char *slug, size_t slug_cap) {
    if (!q || len == 0 || len > 80 || cap < 8 || slug_cap < 8) return false;
    size_t o = 0, s = 0;
    bool prev_sp = true;
    for (uint64_t i = 0; i < len && o + 1 < cap && s + 1 < slug_cap; i++) {
        unsigned char c = q[i];
        if (c == ' ' || c == '\t') {
            if (!prev_sp) { out[o++] = ' '; slug[s++] = '_'; prev_sp = true; }
            continue;
        }
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '\'') {
            char lc = (char)tolower(c);
            out[o++] = lc;
            slug[s++] = (lc == '\'' ? '_' : lc);
            prev_sp = false;
        } else {
            return false;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    while (s > 0 && slug[s - 1] == '_') s--;
    out[o] = 0; slug[s] = 0;
    return o > 0 && s > 0;
}

static bool ldict_cache_path(const char *slug, char *out, size_t cap) {
    const char *home = getenv("HOME");
    if (!home || !home[0] || !slug || !slug[0]) return false;
    int w = snprintf(out, cap, "%s/.cache/" BRAND_DIR "/dict/%s.tsv", home, slug);
    return w > 0 && (size_t)w < cap;
}

static size_t ldict_read_cache(const char *slug, char *out, size_t cap) {
    if (!out || cap < 2u) return 0;
    char p[512];
    if (!ldict_cache_path(slug, p, sizeof(p))) return 0;
    struct stat st;
    if (stat(p, &st) != 0) return 0;
    if (time(NULL) - st.st_mtime > 30 * 86400) return 0;
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    size_t n = fread(out, 1, cap - 1u, f);
    bool hit_cap = (n == cap - 1u && fgetc(f) != EOF);
    fclose(f);
    if (hit_cap) {
        while (n > 0u && ((unsigned char)out[n - 1u] & 0xC0u) == 0x80u) n--;
        if (n > 0u && (unsigned char)out[n - 1u] >= 0xC0u) n--;
    }
    out[n] = 0;
    return n;
}

static void ldict_write_cache(const char *slug, const char *data, size_t len) {
    char p[512];
    if (!slug || !data || len == 0 || !ldict_cache_path(slug, p, sizeof(p))) return;
    (void)gui2_linux_write_private_bytes(p, (const uint8_t *)data, len);
}

static char *ldict_curl_get(const char *url, size_t max_b) {
    if (!url || !url[0] || !gui2_linux_has_cmd("curl")) return NULL;
    char *buf = (char *)malloc(max_b + 1u);
    if (!buf) return NULL;
    char *argv[] = {
        (char *)"curl", (char *)"--silent", (char *)"--fail",
        (char *)"--proto", (char *)"=https",
        (char *)"--connect-timeout", (char *)"2",
        (char *)"--max-time", (char *)"3",
        (char *)"-A", (char *)BRAND_NAME "/0.2 (+" BRAND_REPO_URL ")",
        (char *)"--", (char *)url, NULL
    };
    Gui2LinuxChildOpts opts = { .timeout_ms = 4000, .merge_stderr = false, .drain_to_eof = true };
    int code = 127;
    size_t got = gui2_linux_run_child(argv, &opts, buf, max_b + 1u, &code);
    if (got == 0 || code != 0) {
        free(buf);
        return NULL;
    }
    return buf;
}

static void ldict_urlencode(const char *src, char *dst, size_t cap) {
    size_t o = 0;
    for (const char *p = src; *p && o + 4 < cap; p++) {
        if (*p == ' ') { dst[o++] = '%'; dst[o++] = '2'; dst[o++] = '0'; }
        else dst[o++] = *p;
    }
    dst[o] = 0;
}

static size_t ldict_append(char *buf, size_t cap, size_t pos, const char *s) {
    if (!s || pos + 1 >= cap) return pos;
    size_t n = strlen(s);
    if (n > cap - 1 - pos) n = cap - 1 - pos;
    memcpy(buf + pos, s, n);
    pos += n;
    buf[pos] = 0;
    return pos;
}

typedef struct { uint64_t host; uint64_t seq; char word[96]; char slug[96]; } LDictJob;

static void *ldict_thread(void *arg) {
    LDictJob *j = (LDictJob *)arg;
    char enc[192]; ldict_urlencode(j->word, enc, sizeof(enc));

    char u_def[384], u_syn[384], u_wik[384];
    snprintf(u_def, sizeof(u_def), "https://api.dictionaryapi.dev/api/v2/entries/en/%s", enc);
    snprintf(u_syn, sizeof(u_syn), "https://api.datamuse.com/words?ml=%s&max=20", enc);
    snprintf(u_wik, sizeof(u_wik), "https://en.wiktionary.org/w/api.php?action=query&titles=%s&prop=extracts&explaintext=1&format=json", enc);

    char *j_def = ldict_curl_get(u_def, 65536);
    char *j_syn = ldict_curl_get(u_syn, 32768);
    char *j_wik = ldict_curl_get(u_wik, 65536);

    char out[65536];
    size_t pos = 0;
    out[0] = 0;

    if (!j_def && !j_syn && !j_wik) {
        pos = ldict_append(out, sizeof(out), pos, "DICT_V1\tMISS\tWiktionary · Datamuse\n");
    } else {
        char phon[96] = {0};
        if (j_def) dict_json_str(j_def, "phonetic", phon, sizeof(phon));
        pos = ldict_append(out, sizeof(out), pos, "DICT_V1\tOK\tWiktionary · Datamuse\n");
        char hline[320];
        snprintf(hline, sizeof(hline), "HEAD\t%s\t\t%s\t\n", j->word, phon);
        pos = ldict_append(out, sizeof(out), pos, hline);

        // Parse definitions from dictionaryapi.dev JSON
        if (j_def) {
            const char *p = j_def;
            int defs = 0;
            char last_pos[48] = {0};
            while ((p = strstr(p, "\"partOfSpeech\"")) != NULL && defs < 8) {
                char pos_s[48] = {0};
                dict_json_str(p, "partOfSpeech", pos_s, sizeof(pos_s));
                if (pos_s[0] && strcmp(pos_s, last_pos) != 0) {
                    dict_copy_str(last_pos, sizeof(last_pos), pos_s);
                    char pl[96]; snprintf(pl, sizeof(pl), "POS\t%s\t\n", pos_s);
                    pos = ldict_append(out, sizeof(out), pos, pl);
                }
                const char *next_pos = strstr(p + 14, "\"partOfSpeech\"");
                const char *dp = p;
                int sn = 1;
                while ((dp = strstr(dp, "\"definition\"")) != NULL && (!next_pos || dp < next_pos) && defs < 8) {
                    char df[384] = {0}, ex[256] = {0};
                    dict_json_str(dp, "definition", df, sizeof(df));
                    const char *nx = strstr(dp + 12, "\"definition\"");
                    const char *ep = strstr(dp, "\"example\"");
                    if (ep && (!nx || ep < nx) && (!next_pos || ep < next_pos)) dict_json_str(ep, "example", ex, sizeof(ex));
                    if (df[0]) {
                        char dl[720];
                        snprintf(dl, sizeof(dl), "DEF\t%d\t0\t\t%s\t%s\t\n", sn++, df, ex);
                        pos = ldict_append(out, sizeof(out), pos, dl);
                        defs++;
                    }
                    dp += 12;
                }
                p += 14;
            }
        }

        // Parse synonyms from Datamuse JSON
        if (j_syn && strstr(j_syn, "\"word\"")) {
            pos = ldict_append(out, sizeof(out), pos, "THES_POS\tsynonyms\nTHES_SENSE\t1\t\n");
            const char *p = j_syn;
            int count = 0;
            while ((p = strstr(p, "\"word\"")) != NULL && count < 18) {
                char w[64] = {0};
                dict_json_str(p, "word", w, sizeof(w));
                const char *nx = strstr(p + 6, "\"word\"");
                bool is_core = (count < 5);
                const char *pr = strstr(p, "primary_rel");
                if (pr && (!nx || pr < nx)) is_core = true;
                if (w[0] && strcasecmp(w, j->word) != 0) {
                    char sl[128];
                    snprintf(sl, sizeof(sl), "SYN\t0\t%d\t\t%s\n", is_core ? 1 : 0, w);
                    pos = ldict_append(out, sizeof(out), pos, sl);
                    count++;
                }
                p += 6;
            }
        }

        // Parse === Etymology === from Wiktionary extract
        if (j_wik) {
            char ext[4096] = {0};
            if (dict_json_str(j_wik, "extract", ext, sizeof(ext))) {
                const char *et = strstr(ext, "=== Etymology ===");
                if (!et) et = strstr(ext, "=== Etymology 1 ===");
                if (et) {
                    et = strchr(et, '=');
                    while (et && (*et == '=' || *et == ' ' || isalpha((unsigned char)*et) || isdigit((unsigned char)*et))) {
                        if (strncmp(et, "===", 3) == 0 && et > ext + 3) { et += 3; break; }
                        et++;
                    }
                    while (et && *et == ' ') et++;
                    if (et && *et) {
                        const char *stop = strstr(et, "===");
                        char eb[512];
                        size_t el = gui2_linux_utf8_floor((const uint8_t *)et, stop ? (size_t)(stop - et) : strlen(et), sizeof(eb) - 1u);
                        memcpy(eb, et, el); eb[el] = 0;
                        dict_trim_clean(eb);
                        if (eb[0]) {
                            char eln[600];
                            snprintf(eln, sizeof(eln), "ETYM\t\t%s\n", eb);
                            pos = ldict_append(out, sizeof(out), pos, eln);
                        }
                    }
                }
            }
        }
        ldict_write_cache(j->slug, out, pos);
    }

    free(j_def); free(j_syn); free(j_wik);
    pthread_mutex_lock(&g_ldict_mu);
    if (j->seq == g_ldict_seq && pos > 0) {
        memcpy(g_ldict_tsv, out, pos + 1);
        g_ldict_len = pos;
    }
    pthread_mutex_unlock(&g_ldict_mu);
    gui2_linux_shell_post_menu(j->host, GUI2_MENU_DICT_READY, 0);
    free(j);
    return NULL;
}

uint64_t switchblade_mac_dict_lookup(const uint8_t *q, uint64_t ql, uint8_t *buf, uint64_t cap) {
    char word[96], slug[96];
    if (!buf || cap == 0 || !ldict_sanitize_word(q, ql, word, sizeof(word), slug, sizeof(slug))) return 0;
    return (uint64_t)ldict_read_cache(slug, (char *)buf, (size_t)cap);
}

uint64_t switchblade_mac_dict_request(uint64_t host, const uint8_t *q, uint64_t ql) {
    char word[96], slug[96];
    if (!host || !ldict_sanitize_word(q, ql, word, sizeof(word), slug, sizeof(slug))) return 0;
    LDictJob *j = (LDictJob *)calloc(1, sizeof(LDictJob));
    if (!j) return 0;
    j->host = host;
    dict_copy_str(j->word, sizeof(j->word), word);
    dict_copy_str(j->slug, sizeof(j->slug), slug);
    pthread_mutex_lock(&g_ldict_mu);
    j->seq = ++g_ldict_seq;
    pthread_mutex_unlock(&g_ldict_mu);
    pthread_t th;
    if (pthread_create(&th, NULL, ldict_thread, j) != 0) { free(j); return 0; }
    pthread_detach(th);
    return 1;
}

uint64_t switchblade_mac_dict_read(uint64_t host, uint8_t *buf, uint64_t cap) {
    (void)host;
    if (!buf || cap == 0) return 0;
    pthread_mutex_lock(&g_ldict_mu);
    size_t n = gui2_linux_utf8_floor((const uint8_t *)g_ldict_tsv, g_ldict_len, (size_t)cap);
    if (n > 0) memcpy(buf, g_ldict_tsv, n);
    g_ldict_len = 0;
    pthread_mutex_unlock(&g_ldict_mu);
    return (uint64_t)n;
}
