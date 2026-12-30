// Pure vCard 2.1/3.0 reader for Windows Contacts; included by contacts_win_core.h.
#pragma once

// ---------------------------------------------------------------------------------------------
// vCard 2.1/3.0 reader (unfolds continuation and QP soft-break lines; collects
// N/FN/ORG/TITLE/NICKNAME/EMAIL/TEL/ADR/BDAY).
// ---------------------------------------------------------------------------------------------

static inline void sb_trim_span(const char **start, const char **end, bool strip_quotes) {
    const char *s = *start;
    const char *e = *end;
    while (s < e && (*s == ' ' || *s == '\t' || (strip_quotes && *s == '"'))) s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || (strip_quotes && e[-1] == '"'))) e--;
    *start = s;
    *end = e;
}

static inline bool sb_vcard_params_is_qp(const char *params, size_t len) {
    if (!params || len == 0u) return false;
    const char *p = params;
    const char *end = params + len;
    while (p < end) {
        const char *semi = (const char *)memchr(p, ';', (size_t)(end - p));
        const char *seg = p;
        const char *seg_end = semi ? semi : end;
        sb_trim_span(&seg, &seg_end, false);
        const char *eq = (const char *)memchr(seg, '=', (size_t)(seg_end - seg));
        if (!eq) {
            if (sb_ascii_ieq_n(seg, (size_t)(seg_end - seg), "QUOTED-PRINTABLE")) return true;
        } else {
            const char *ks = seg, *ke = eq;
            const char *vs = eq + 1, *ve = seg_end;
            sb_trim_span(&ks, &ke, false);
            sb_trim_span(&vs, &ve, true);
            if (sb_ascii_ieq_n(ks, (size_t)(ke - ks), "ENCODING") &&
                sb_ascii_ieq_n(vs, (size_t)(ve - vs), "QUOTED-PRINTABLE")) {
                return true;
            }
        }
        p = semi ? semi + 1 : end;
    }
    return false;
}

static inline bool sb_vcard_param_value(const char *params, size_t len, const char *key,
                                        const char **val_start, const char **val_end) {
    if (!params || len == 0u || !key) return false;
    const char *p = params;
    const char *end = params + len;
    while (p < end) {
        const char *semi = (const char *)memchr(p, ';', (size_t)(end - p));
        const char *seg = p;
        const char *seg_end = semi ? semi : end;
        const char *eq = (const char *)memchr(seg, '=', (size_t)(seg_end - seg));
        if (eq) {
            const char *ks = seg, *ke = eq;
            sb_trim_span(&ks, &ke, false);
            if (sb_ascii_ieq_n(ks, (size_t)(ke - ks), key)) {
                const char *vs = eq + 1, *ve = seg_end;
                sb_trim_span(&vs, &ve, true);
                *val_start = vs;
                *val_end = ve;
                return true;
            }
        }
        p = semi ? semi + 1 : end;
    }
    return false;
}

typedef enum {
    SB_VCARD_CS_UTF8 = 0,
    SB_VCARD_CS_LATIN1,
    SB_VCARD_CS_LATIN9,
    SB_VCARD_CS_CP1252,
} SbVcardCharset;

static inline SbVcardCharset sb_vcard_parse_charset(const char *params, size_t len) {
    const char *vs = NULL, *ve = NULL;
    if (!sb_vcard_param_value(params, len, "CHARSET", &vs, &ve)) return SB_VCARD_CS_UTF8;
    size_t n = (size_t)(ve - vs);
    if (sb_ascii_ieq_n(vs, n, "ISO-8859-1") || sb_ascii_ieq_n(vs, n, "ISO_8859-1") ||
        sb_ascii_ieq_n(vs, n, "ISO8859-1") || sb_ascii_ieq_n(vs, n, "LATIN1") ||
        sb_ascii_ieq_n(vs, n, "LATIN-1") || sb_ascii_ieq_n(vs, n, "L1") ||
        sb_ascii_ieq_n(vs, n, "CP819") || sb_ascii_ieq_n(vs, n, "IBM819")) {
        return SB_VCARD_CS_LATIN1;
    }
    if (sb_ascii_ieq_n(vs, n, "ISO-8859-15") || sb_ascii_ieq_n(vs, n, "ISO_8859-15") ||
        sb_ascii_ieq_n(vs, n, "ISO8859-15") || sb_ascii_ieq_n(vs, n, "LATIN9") ||
        sb_ascii_ieq_n(vs, n, "LATIN-9")) {
        return SB_VCARD_CS_LATIN9;
    }
    if (sb_ascii_ieq_n(vs, n, "WINDOWS-1252") || sb_ascii_ieq_n(vs, n, "CP1252") ||
        sb_ascii_ieq_n(vs, n, "CP-1252")) {
        return SB_VCARD_CS_CP1252;
    }
    return SB_VCARD_CS_UTF8;
}

static inline bool sb_is_valid_utf8(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned char b = *p;
        if (b < 0x80u) {
            p++;
        } else if (b >= 0xC2u && b <= 0xDFu) {
            if ((p[1] & 0xC0u) != 0x80u) return false;
            p += 2;
        } else if (b >= 0xE0u && b <= 0xEFu) {
            if ((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u) return false;
            if ((b == 0xE0u && p[1] < 0xA0u) || (b == 0xEDu && p[1] >= 0xA0u)) return false;
            p += 3;
        } else if (b >= 0xF0u && b <= 0xF4u) {
            if ((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u || (p[3] & 0xC0u) != 0x80u) return false;
            if ((b == 0xF0u && p[1] < 0x90u) || (b == 0xF4u && p[1] >= 0x90u)) return false;
            p += 4;
        } else {
            return false;
        }
    }
    return true;
}

static inline uint32_t sb_vcard_byte_to_cp(unsigned char b, SbVcardCharset cs) {
    static const uint16_t k_cp1252[32] = {
        0x20ACu, 0x0081u, 0x201Au, 0x0192u, 0x201Eu, 0x2026u, 0x2020u, 0x2021u,
        0x02C6u, 0x2030u, 0x0160u, 0x2039u, 0x0152u, 0x008Du, 0x017Du, 0x008Fu,
        0x0090u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2022u, 0x2013u, 0x2014u,
        0x02DCu, 0x2122u, 0x0161u, 0x203Au, 0x0153u, 0x009Du, 0x017Eu, 0x0178u,
    };
    if (cs == SB_VCARD_CS_CP1252 && b >= 0x80u && b <= 0x9Fu) return k_cp1252[b - 0x80u];
    if (cs == SB_VCARD_CS_LATIN9) {
        switch (b) {
            case 0xA4u: return 0x20ACu;
            case 0xA6u: return 0x0160u;
            case 0xA8u: return 0x0161u;
            case 0xB4u: return 0x017Du;
            case 0xB8u: return 0x017Eu;
            case 0xBCu: return 0x0152u;
            case 0xBDu: return 0x0153u;
            case 0xBEu: return 0x0178u;
            default: break;
        }
    }
    return b;
}

// Converts a single-byte vCard 2.1 field to UTF-8 in place. For non-QP lines (force == false),
// already-valid UTF-8 is left alone so files pre-converted from CP_ACP are not double-encoded.
static inline void sb_vcard_transcode_inplace(char *buf, size_t cap, SbVcardCharset cs, bool force) {
    if (cs == SB_VCARD_CS_UTF8 || !buf || cap == 0u) return;
    if (!force && sb_is_valid_utf8(buf)) return;
    char tmp[SB_CONTACTS_FIELD_MAX];
    size_t limit = cap < sizeof(tmp) ? cap : sizeof(tmp);
    size_t o = 0u;
    for (const unsigned char *p = (const unsigned char *)buf; *p; p++) {
        char u[4];
        size_t un = sb_utf8_encode(sb_vcard_byte_to_cp(*p, cs), u);
        if (un == 0u) continue;
        if (o + un >= limit) break;
        memcpy(tmp + o, u, un);
        o += un;
    }
    tmp[o] = 0;
    memcpy(buf, tmp, o + 1u);
}

static inline int sb_vcard_omit_year(const char *params, size_t len) {
    const char *vs = NULL, *ve = NULL;
    if (!sb_vcard_param_value(params, len, "X-APPLE-OMIT-YEAR", &vs, &ve)) return 0;
    if (vs == ve || (size_t)(ve - vs) > 4u) return 0;
    int year = 0;
    for (const char *p = vs; p < ve; p++) {
        if (*p < '0' || *p > '9') return 0;
        year = year * 10 + (*p - '0');
    }
    return year;
}

static inline bool sb_vcard_next_line(const char **cursor, SbOut *line) {
    line->n = 0;
    line->overflow = false;
    if (line->p) line->p[0] = 0;
    const char *p = *cursor;
    if (!p || !*p) return false;
    bool checked_head = false;
    bool is_qp = false;
    size_t colon_pos = 0u;
    for (;;) {
        const char *start = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        bool ended_eq = (p > start && p[-1] == '=');
        if (p > start) sb_out_bytes(line, start, (size_t)(p - start));
        if (!checked_head && !line->overflow && line->p) {
            const char *colon = (const char *)memchr(line->p, ':', line->n);
            if (colon) {
                checked_head = true;
                colon_pos = (size_t)(colon - line->p);
                const char *semi = (const char *)memchr(line->p, ';', colon_pos);
                if (semi) is_qp = sb_vcard_params_is_qp(semi + 1, (size_t)(colon - (semi + 1)));
            }
        }
        if (*p == '\r') p++;
        if (*p == '\n') p++;
        if (is_qp && ended_eq && (line->overflow || (line->n > 0u && line->n - 1u > colon_pos))) {
            if (!line->overflow) {
                line->n--;
                line->p[line->n] = 0;
            }
            if (*p) continue;
            break;
        }
        if (*p == ' ' || *p == '\t') {
            p++;
            continue;
        }
        break;
    }
    *cursor = p;
    return true;
}

static inline void sb_vcard_qp_decode(const char *s, size_t len, char *dst, size_t cap) {
    if (!dst || cap == 0u) return;
    size_t o = 0u;
    bool prev_cr = false;
    for (size_t i = 0u; s && i < len && o + 1u < cap; ) {
        unsigned char b;
        if (s[i] == '=') {
            if (i + 2u < len) {
                int hi = sb_hex_digit(s[i + 1u]);
                int lo = sb_hex_digit(s[i + 2u]);
                if (hi >= 0 && lo >= 0) {
                    b = (unsigned char)((hi << 4) | lo);
                    i += 3u;
                    if (b == 0u) { prev_cr = false; continue; }
                } else {
                    b = '=';
                    i++;
                }
            } else if (i + 1u == len) {
                break;
            } else {
                b = '=';
                i++;
            }
        } else if (s[i] == '\\' && i + 1u < len && s[i + 1u] == ';') {
            b = ';';
            i += 2u;
        } else {
            b = (unsigned char)s[i++];
        }
        if (b == '\r') {
            dst[o++] = '\n';
            prev_cr = true;
        } else if (b == '\n' && prev_cr) {
            prev_cr = false;
        } else {
            dst[o++] = (char)b;
            prev_cr = false;
        }
    }
    dst[o] = 0;
}

static inline void sb_vcard_unescape(const char *s, char *dst, size_t cap) {
    if (!dst || cap == 0u) return;
    size_t o = 0u;
    for (const char *p = s; p && *p && o + 1u < cap; p++) {
        if (*p == '\\' && p[1]) {
            char c = p[1];
            if (c == 'n' || c == 'N') dst[o++] = '\n';
            else if (c == 'r' || c == 'R') dst[o++] = '\r';
            else dst[o++] = c;
            p++;
        } else {
            dst[o++] = *p;
        }
    }
    dst[o] = 0;
}

static inline int sb_vcard_split(const char *s, char out[][SB_CONTACTS_FIELD_MAX], int max,
                                 bool is_qp, SbVcardCharset cs) {
    if (!out || max <= 0) return 0;
    int n = 0;
    if (is_qp) {
        const char *seg = s ? s : "";
        const char *p = seg;
        while (*p && n < max) {
            if (*p == '\\' && p[1] == ';') {
                p += 2;
            } else if (*p == ';') {
                sb_vcard_qp_decode(seg, (size_t)(p - seg), out[n++], SB_CONTACTS_FIELD_MAX);
                p++;
                seg = p;
            } else {
                p++;
            }
        }
        if (n < max) sb_vcard_qp_decode(seg, (size_t)(p - seg), out[n++], SB_CONTACTS_FIELD_MAX);
    } else {
        size_t o = 0u;
        char *cur = out[0];
        cur[0] = 0;
        for (const char *p = s; p && *p; p++) {
            if (*p == '\\' && p[1]) {
                char c = p[1];
                char decoded = (c == 'n' || c == 'N') ? '\n' : c;
                if (o + 1u < SB_CONTACTS_FIELD_MAX) cur[o++] = decoded;
                p++;
            } else if (*p == ';') {
                cur[o] = 0;
                if (++n >= max) break;
                cur = out[n];
                o = 0u;
                cur[0] = 0;
            } else if (o + 1u < SB_CONTACTS_FIELD_MAX) {
                cur[o++] = *p;
            }
        }
        if (n < max) { cur[o] = 0; n++; }
    }
    for (int i = 0; i < n; i++) sb_vcard_transcode_inplace(out[i], SB_CONTACTS_FIELD_MAX, cs, is_qp);
    return n;
}

static inline bool sb_vcard_skip_type_token(const char *tok) {
    return !tok[0] ||
           strcmp(tok, "internet") == 0 || strcmp(tok, "pref") == 0 ||
           strcmp(tok, "voice") == 0 || strcmp(tok, "quoted-printable") == 0 ||
           strcmp(tok, "base64") == 0 || strcmp(tok, "8bit") == 0 ||
           strcmp(tok, "7bit") == 0 || strcmp(tok, "inline") == 0 ||
           strcmp(tok, "content-id") == 0 || strcmp(tok, "cid") == 0 ||
           strcmp(tok, "url") == 0;
}

static inline bool sb_vcard_try_label(const char *s, const char *e, char *out, size_t cap) {
    sb_trim_span(&s, &e, true);
    char tmp[64];
    size_t n = (size_t)(e - s);
    if (n >= sizeof(tmp)) n = sizeof(tmp) - 1u;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    sb_lower_ascii(tmp);
    if (sb_vcard_skip_type_token(tmp)) return false;
    sb_copy_text(out, cap, strcmp(tmp, "cell") == 0 ? "mobile" : tmp);
    return true;
}

// Accepts both vCard 3.0 TYPE=... parameters (including comma lists) and bare vCard 2.1 types.
static inline void sb_vcard_label(const char *params, const char *fallback, char *out, size_t cap) {
    sb_copy_text(out, cap, fallback ? fallback : "");
    if (!params) return;
    const char *p = params;
    const char *end = params + strlen(params);
    while (p < end) {
        const char *semi = (const char *)memchr(p, ';', (size_t)(end - p));
        const char *seg = p;
        const char *seg_end = semi ? semi : end;
        const char *eq = (const char *)memchr(seg, '=', (size_t)(seg_end - seg));
        if (!eq) {
            if (sb_vcard_try_label(seg, seg_end, out, cap)) return;
        } else {
            const char *ks = seg, *ke = eq;
            sb_trim_span(&ks, &ke, false);
            if (sb_ascii_ieq_n(ks, (size_t)(ke - ks), "TYPE")) {
                const char *vp = eq + 1;
                while (vp < seg_end) {
                    const char *comma = (const char *)memchr(vp, ',', (size_t)(seg_end - vp));
                    const char *ve = comma ? comma : seg_end;
                    if (sb_vcard_try_label(vp, ve, out, cap)) return;
                    vp = comma ? comma + 1 : seg_end;
                }
            }
        }
        p = semi ? semi + 1 : end;
    }
}

static inline void sb_vcard_parse(const char *text, const char *open_path, SbOut *out) {
    SbCard *c = sb_card_alloc();
    if (!c) return;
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
        if (sb_ascii_ieq(s, "BEGIN:VCARD")) {
            sb_card_reset(c);
            in_card = true;
            continue;
        }
        if (sb_ascii_ieq(s, "END:VCARD")) {
            if (in_card) {
                sb_out_contact(out, c, open_path, cards, true);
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
        if (params) { *params = 0; params++; }
        char *name = head;
        char *dot = strrchr(name, '.');
        if (dot) name = dot + 1;

        size_t params_len = params ? strlen(params) : 0u;
        bool is_qp = sb_vcard_params_is_qp(params, params_len);
        SbVcardCharset cs = sb_vcard_parse_charset(params, params_len);
        char *value = colon + 1;
        char decoded[SB_CONTACTS_FIELD_MAX];
        if (is_qp) sb_vcard_qp_decode(value, strlen(value), decoded, sizeof(decoded));
        else sb_vcard_unescape(value, decoded, sizeof(decoded));
        sb_vcard_transcode_inplace(decoded, sizeof(decoded), cs, is_qp);

        if (sb_ascii_ieq(name, "FN")) {
            sb_copy_text(c->fn, sizeof(c->fn), decoded);
        } else if (sb_ascii_ieq(name, "N")) {
            char parts[5][SB_CONTACTS_FIELD_MAX];
            int n = sb_vcard_split(value, parts, 5, is_qp, cs);
            if (n > 0) sb_copy_text(c->family, sizeof(c->family), parts[0]);
            if (n > 1) sb_copy_text(c->given, sizeof(c->given), parts[1]);
        } else if (sb_ascii_ieq(name, "NICKNAME")) {
            sb_copy_text(c->nick, sizeof(c->nick), decoded);
        } else if (sb_ascii_ieq(name, "ORG")) {
            char parts[4][SB_CONTACTS_FIELD_MAX];
            int n = sb_vcard_split(value, parts, 4, is_qp, cs);
            if (n > 0) sb_copy_text(c->org, sizeof(c->org), parts[0]);
        } else if (sb_ascii_ieq(name, "TITLE")) {
            sb_copy_text(c->title, sizeof(c->title), decoded);
        } else if (sb_ascii_ieq(name, "EMAIL")) {
            char label[64];
            sb_vcard_label(params, "email", label, sizeof(label));
            sb_add_field(c->emails, &c->n_emails, label, decoded);
        } else if (sb_ascii_ieq(name, "TEL")) {
            char label[64];
            sb_vcard_label(params, "phone", label, sizeof(label));
            sb_add_field(c->phones, &c->n_phones, label, decoded);
        } else if (sb_ascii_ieq(name, "ADR")) {
            char parts[7][SB_CONTACTS_FIELD_MAX];
            int n = sb_vcard_split(value, parts, 7, is_qp, cs);
            char label[64];
            sb_vcard_label(params, "address", label, sizeof(label));
            sb_add_address(c, label, n > 0 ? parts[0] : "", n > 1 ? parts[1] : "",
                           n > 2 ? parts[2] : "", n > 3 ? parts[3] : "",
                           n > 4 ? parts[4] : "", n > 5 ? parts[5] : "", n > 6 ? parts[6] : "");
        } else if (sb_ascii_ieq(name, "BDAY")) {
            sb_parse_birthday_text(decoded, &c->year, &c->month, &c->day);
            int omit_year = sb_vcard_omit_year(params, params_len);
            if (omit_year > 0 && c->year == omit_year) c->year = 0;
        }
    }
    if (in_card) sb_out_contact(out, c, open_path, cards, true);
    free(line.p);
    sb_card_free(c);
}
