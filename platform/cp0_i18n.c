/* PocketRF UI translation, see cp0_i18n.h. */
#include "cp0_i18n.h"
#include "cp0_i18n_catalog.h"

#include <cp0_platform.h>
#include <cp0_cjk.h>
#include <ctype.h>
#include <strings.h>
#include <furi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG "I18n"

#define CP0_I18N_RING   64
#define CP0_I18N_CAPS   8
#define CP0_I18N_MAXLEN 2048

static const struct {
    const char* code; /* saved in ~/.pocketrf/language */
    const char* name; /* in the language itself */
    const Cp0I18nCatalog* catalog;
    const char* glyphs; /* regional CJK glyph shapes (cp0_cjk_set_variant) */
} cp0_i18n_langs[Cp0LangCount] = {
    [Cp0LangEnglish] = {"en", "English", NULL, NULL},
    [Cp0LangChineseSimplified] = {"zh-Hans", "简体中文", &cp0_i18n_catalog_zh_hans, NULL},
    [Cp0LangChineseTraditional] = {"zh-Hant", "繁體中文", &cp0_i18n_catalog_zh_hant, "zh_tw"},
    [Cp0LangJapanese] = {"ja", "日本語", &cp0_i18n_catalog_ja, "ja"},
    [Cp0LangKorean] = {"ko", "한국어", &cp0_i18n_catalog_ko, "ko"},
    [Cp0LangSpanish] = {"es", "Español", &cp0_i18n_catalog_es, NULL},
    [Cp0LangPortuguese] = {"pt", "Português", &cp0_i18n_catalog_pt, NULL},
    [Cp0LangGerman] = {"de", "Deutsch", &cp0_i18n_catalog_de, NULL},
    [Cp0LangRussian] = {"ru", "Русский", &cp0_i18n_catalog_ru, NULL},
};

static struct {
    Cp0Lang lang;
    const Cp0I18nCatalog* catalog;
    const char* context;
    void* suppress_owner;
    int suppress;
    char* ring[CP0_I18N_RING];
    size_t ring_pos;
    FILE* misses; /* $POCKETRF_I18N_MISSES: log of drawn strings without a translation */
} cp0_i18n;

static void cp0_i18n_apply(Cp0Lang lang) {
    if(lang >= Cp0LangCount) lang = Cp0LangEnglish;
    cp0_cjk_set_variant(cp0_i18n_langs[lang].glyphs);
    cp0_i18n.lang = lang;
    cp0_i18n.catalog = cp0_i18n_langs[lang].catalog;
}

/* "de", "de_DE.UTF-8", "zh-Hant", "zh_TW", ... */
static Cp0Lang cp0_i18n_parse(const char* code) {
    for(int i = 0; i < Cp0LangCount; i++) {
        if(strcasecmp(code, cp0_i18n_langs[i].code) == 0) return (Cp0Lang)i;
    }
    if(strncasecmp(code, "zh", 2) == 0) {
        if(strcasestr(code, "hant") || strcasestr(code, "tw") || strcasestr(code, "hk") ||
           strcasestr(code, "mo"))
            return Cp0LangChineseTraditional;
        return Cp0LangChineseSimplified;
    }
    for(int i = 0; i < Cp0LangCount; i++) {
        const char* c = cp0_i18n_langs[i].code;
        if(strlen(c) == 2 && strncasecmp(code, c, 2) == 0 && !isalpha((unsigned char)code[2]))
            return (Cp0Lang)i;
    }
    return Cp0LangEnglish;
}

void cp0_i18n_init(void) {
    char path[600];
    char code[32] = "";
    const char* env = getenv("POCKETRF_LANG");
    if(env && env[0]) {
        snprintf(code, sizeof(code), "%s", env);
    } else {
        cp0_data_path(path, sizeof(path), "language");
        cp0_read_file(path, code, sizeof(code));
    }
    cp0_i18n_apply(code[0] ? cp0_i18n_parse(code) : Cp0LangEnglish);
    const char* misses = getenv("POCKETRF_I18N_MISSES");
    if(misses && misses[0]) cp0_i18n.misses = fopen(misses, "a");
}

Cp0Lang cp0_i18n_get(void) {
    return cp0_i18n.lang;
}

void cp0_i18n_set(Cp0Lang lang) {
    cp0_i18n_apply(lang);
    char path[600];
    cp0_data_path(path, sizeof(path), "language");
    FILE* f = fopen(path, "w");
    if(f) {
        fprintf(f, "%s\n", cp0_i18n_langs[cp0_i18n.lang].code);
        fclose(f);
    } else {
        FURI_LOG_E(TAG, "cannot save %s", path);
    }
}

const char* cp0_i18n_name(Cp0Lang lang) {
    return lang < Cp0LangCount ? cp0_i18n_langs[lang].name : "";
}

void cp0_i18n_set_context(const char* appid) {
    cp0_i18n.context = appid;
}

void cp0_i18n_suppress(bool suppress) {
    if(suppress) {
        if(cp0_i18n.suppress++ == 0) cp0_i18n.suppress_owner = cp0_self();
    } else if(cp0_i18n.suppress > 0) {
        cp0_i18n.suppress--;
    }
}

/* ---- exact entries ---------------------------------------------------- */

static int cp0_i18n_cmp_n(const char* key, const char* s, size_t n) {
    int r = strncmp(key, s, n);
    if(r != 0) return r;
    return key[n] == '\0' ? 0 : 1;
}

/* Entry for the first n bytes of s: the current app's own entry, else the
 * entry for all apps. */
static const char* cp0_i18n_exact(const char* s, size_t n) {
    const Cp0I18nCatalog* cat = cp0_i18n.catalog;
    size_t lo = 0, hi = cat->exact_count;
    while(lo < hi) {
        size_t mid = (lo + hi) / 2;
        if(cp0_i18n_cmp_n(cat->exact[mid].en, s, n) < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    const char* generic = NULL;
    for(size_t i = lo; i < cat->exact_count && cp0_i18n_cmp_n(cat->exact[i].en, s, n) == 0;
        i++) {
        const char* ctx = cat->exact[i].ctx;
        if(ctx == NULL) {
            generic = cat->exact[i].tr;
        } else if(cp0_i18n.context && strcmp(ctx, cp0_i18n.context) == 0) {
            return cat->exact[i].tr;
        }
    }
    return generic;
}

/* ---- printf-style entries -------------------------------------------- */

typedef struct {
    const char* at;
    size_t len;
} Cp0I18nCap;

typedef struct {
    char conv; /* d u x o f c s, or 0 for the end of the format */
    bool pad; /* a width: leading spaces or zeros allowed */
    int arg; /* N of %N$, else 0 */
    const char* next; /* format after the conversion */
} Cp0I18nSpec;

/* Parse the conversion at fmt (just after '%'). */
static bool cp0_i18n_spec(const char* fmt, Cp0I18nSpec* spec) {
    const char* p = fmt;
    spec->arg = 0;
    spec->pad = false;
    const char* q = p;
    int n = 0;
    while(*q >= '0' && *q <= '9') n = n * 10 + (*q++ - '0');
    if(*q == '$' && q != p) {
        spec->arg = n;
        p = q + 1;
    }
    while(*p && strchr("-+ 0#", *p)) {
        if(*p == '0' || *p == ' ') spec->pad = true;
        p++;
    }
    if(*p == '*') return false;
    while(*p >= '0' && *p <= '9') {
        spec->pad = true;
        p++;
    }
    if(*p == '.') {
        p++;
        while(*p >= '0' && *p <= '9') p++;
    }
    while(*p && strchr("hlzjtLq", *p)) p++;
    switch(*p) {
    case 'd':
    case 'i':
        spec->conv = 'd';
        break;
    case 'u':
        spec->conv = 'u';
        break;
    case 'x':
    case 'X':
        spec->conv = 'x';
        break;
    case 'o':
        spec->conv = 'o';
        break;
    case 'f':
    case 'F':
    case 'e':
    case 'E':
    case 'g':
    case 'G':
        spec->conv = 'f';
        break;
    case 'c':
        spec->conv = 'c';
        break;
    case 's':
    case 'p':
        spec->conv = 's';
        break;
    default:
        return false;
    }
    spec->next = p + 1;
    return true;
}

/* Longest run at s that a numeric conversion could have printed. */
static size_t cp0_i18n_number_len(char conv, bool pad, const char* s) {
    size_t i = 0;
    if(pad)
        while(s[i] == ' ') i++;
    if((conv == 'd' || conv == 'f') && (s[i] == '-' || s[i] == '+')) i++;
    size_t digits = 0;
    for(;; i++, digits++) {
        char c = s[i];
        bool ok = (c >= '0' && c <= '9');
        if(conv == 'x') ok = ok || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if(conv == 'o') ok = c >= '0' && c <= '7';
        if(!ok) break;
    }
    if(conv == 'f' && s[i] == '.') {
        size_t j = i + 1;
        while(s[j] >= '0' && s[j] <= '9') j++;
        if(j > i + 1 || digits) i = j;
        digits += j - i;
    }
    return digits ? i : 0;
}

static size_t cp0_i18n_utf8_len(const char* s) {
    unsigned char c = (unsigned char)s[0];
    if(c == 0) return 0;
    size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    for(size_t i = 1; i < n; i++) {
        if(s[i] == '\0') return i;
    }
    return n;
}

/* Match format fmt against s[0..end). caps gets one entry per conversion. */
static bool cp0_i18n_match(
    const char* fmt,
    const char* s,
    const char* end,
    Cp0I18nCap* caps,
    size_t ncap,
    int depth) {
    if(depth > 12) return false;
    while(*fmt) {
        if(*fmt != '%' || fmt[1] == '%') {
            if(s >= end || *s != *fmt) return false;
            fmt += (*fmt == '%') ? 2 : 1;
            s++;
            continue;
        }
        Cp0I18nSpec spec;
        if(!cp0_i18n_spec(fmt + 1, &spec) || ncap >= CP0_I18N_CAPS) return false;
        size_t avail = (size_t)(end - s);
        if(spec.conv == 's') {
            /* shortest first; a trailing %s takes the rest */
            if(*spec.next == '\0') {
                caps[ncap] = (Cp0I18nCap){s, avail};
                return true;
            }
            for(size_t len = 0; len <= avail; len++) {
                if(len && ((unsigned char)s[len] & 0xC0) == 0x80) continue;
                caps[ncap] = (Cp0I18nCap){s, len};
                if(cp0_i18n_match(spec.next, s + len, end, caps, ncap + 1, depth + 1))
                    return true;
            }
            return false;
        }
        if(spec.conv == 'c') {
            size_t len = cp0_i18n_utf8_len(s);
            if(len == 0 || len > avail) return false;
            caps[ncap] = (Cp0I18nCap){s, len};
            s += len;
            ncap++;
            fmt = spec.next;
            continue;
        }
        size_t max = cp0_i18n_number_len(spec.conv, spec.pad, s);
        if(max > avail) max = avail;
        if(max == 0) return false;
        for(size_t len = max; len > 0; len--) {
            caps[ncap] = (Cp0I18nCap){s, len};
            if(cp0_i18n_match(spec.next, s + len, end, caps, ncap + 1, depth + 1)) return true;
        }
        return false;
    }
    return s == end;
}

static size_t cp0_i18n_count_specs(const char* fmt) {
    size_t n = 0;
    for(const char* p = fmt; *p; p++) {
        if(*p != '%') continue;
        if(p[1] == '%') {
            p++;
            continue;
        }
        n++;
    }
    return n;
}

/* Fill the translation tr with the values caught in caps. */
static size_t cp0_i18n_fill(const char* tr, const Cp0I18nCap* caps, size_t ncap, char* out, size_t size) {
    size_t o = 0;
    size_t next_arg = 0;
    for(const char* p = tr; *p && o + 1 < size;) {
        if(*p != '%') {
            out[o++] = *p++;
            continue;
        }
        if(p[1] == '%') {
            out[o++] = '%';
            p += 2;
            continue;
        }
        Cp0I18nSpec spec;
        if(!cp0_i18n_spec(p + 1, &spec)) {
            out[o++] = *p++;
            continue;
        }
        size_t idx = spec.arg ? (size_t)(spec.arg - 1) : next_arg++;
        if(idx < ncap) {
            size_t len = caps[idx].len;
            if(o + len >= size) len = size - o - 1;
            memcpy(out + o, caps[idx].at, len);
            o += len;
        }
        p = spec.next;
    }
    out[o] = '\0';
    return o;
}

/* Translate s[0..n) with a printf-style entry into out. */
static bool cp0_i18n_format(const char* s, size_t n, char* out, size_t size) {
    const Cp0I18nCatalog* cat = cp0_i18n.catalog;
    const Cp0I18nEntry* generic = NULL;
    Cp0I18nCap generic_caps[CP0_I18N_CAPS];
    Cp0I18nCap caps[CP0_I18N_CAPS];
    for(size_t i = 0; i < cat->format_count; i++) {
        const Cp0I18nEntry* e = &cat->format[i];
        if(e->ctx && (!cp0_i18n.context || strcmp(e->ctx, cp0_i18n.context) != 0)) continue;
        if(!e->ctx && generic) continue;
        /* cheap reject: the literal text before the first conversion */
        size_t lit = strcspn(e->en, "%");
        if(lit > n || memcmp(e->en, s, lit) != 0) continue;
        if(!cp0_i18n_match(e->en, s, s + n, caps, 0, 0)) continue;
        if(e->ctx) {
            cp0_i18n_fill(e->tr, caps, cp0_i18n_count_specs(e->en), out, size);
            return true;
        }
        generic = e;
        memcpy(generic_caps, caps, sizeof(caps));
    }
    if(!generic) return false;
    cp0_i18n_fill(generic->tr, generic_caps, cp0_i18n_count_specs(generic->en), out, size);
    return true;
}

/* ---- public lookup ------------------------------------------------------ */

static bool cp0_i18n_has_letters(const char* s) {
    for(; *s; s++) {
        char c = *s;
        if((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return true;
    }
    return false;
}

static void cp0_i18n_log_miss(const char* s, size_t n) {
    if(!cp0_i18n.misses) return;
    for(size_t i = 0; i < n; i++) {
        if((unsigned char)s[i] >= 0x80) return; /* already translated */
    }
    fprintf(cp0_i18n.misses, "%s\t", cp0_i18n.context ? cp0_i18n.context : "-");
    for(size_t i = 0; i < n; i++) {
        char c = s[i];
        if(c == '\n')
            fputs("\\n", cp0_i18n.misses);
        else if(c == '\r')
            fputs("\\r", cp0_i18n.misses);
        else
            fputc(c, cp0_i18n.misses);
    }
    fputc('\n', cp0_i18n.misses);
    fflush(cp0_i18n.misses);
}

/* Translate one line s[0..n) into out. False when it has no translation.
 * Leading format marks (ESC + one character: bold, centre...) are kept. */
static bool cp0_i18n_line(const char* s, size_t n, char* out, size_t size) {
    size_t pre = 0;
    while(pre + 1 < n && s[pre] == '\e') pre += 2;
    if(pre >= size) return false;
    const char* tr = cp0_i18n_exact(s, n);
    if(tr) {
        snprintf(out, size, "%s", tr);
        return true;
    }
    if(cp0_i18n_format(s, n, out, size)) return true;
    if(pre == 0) return false;
    memcpy(out, s, pre);
    tr = cp0_i18n_exact(s + pre, n - pre);
    if(tr) {
        snprintf(out + pre, size - pre, "%s", tr);
        return true;
    }
    return cp0_i18n_format(s + pre, n - pre, out + pre, size - pre);
}

static bool cp0_i18n_line_has_letters(const char* s, size_t n) {
    for(size_t i = 0; i < n; i++) {
        char c = s[i];
        if((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return true;
    }
    return false;
}

/* Translation into buf; NULL when nothing changes. Exact whole-string hits
 * return the catalog string itself (*is_static). */
static const char* cp0_i18n_translate(const char* str, char* buf, size_t size, bool* is_static) {
    *is_static = false;
    if(!str || !cp0_i18n.catalog) return NULL;
    if(cp0_i18n.suppress > 0 && cp0_i18n.suppress_owner == cp0_self()) return NULL;
    if(!cp0_i18n_has_letters(str)) return NULL;
    size_t len = strlen(str);
    const char* tr = cp0_i18n_exact(str, len);
    if(tr) {
        *is_static = true;
        return tr;
    }
    if(len >= CP0_I18N_MAXLEN) return NULL;
    if(!strchr(str, '\n')) {
        if(cp0_i18n_line(str, len, buf, size)) return buf;
        cp0_i18n_log_miss(str, len);
        return NULL;
    }
    /* line by line */
    size_t o = 0;
    bool changed = false;
    char line[CP0_I18N_MAXLEN];
    for(const char* p = str; *p;) {
        const char* nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        size_t body = n;
        if(body && p[body - 1] == '\r') body--;
        if(body && cp0_i18n_line(p, body, line, sizeof(line))) {
            changed = true;
            size_t l = strlen(line);
            if(o + l + (n - body) + 1 >= size) return NULL;
            memcpy(buf + o, line, l);
            o += l;
            memcpy(buf + o, p + body, n - body);
            o += n - body;
        } else {
            if(body && cp0_i18n_line_has_letters(p, body)) cp0_i18n_log_miss(p, body);
            if(o + n + 1 >= size) return NULL;
            memcpy(buf + o, p, n);
            o += n;
        }
        if(!nl) break;
        buf[o++] = '\n';
        p = nl + 1;
    }
    buf[o] = '\0';
    return changed ? buf : NULL;
}

const char* cp0_tr(const char* str) {
    char buf[CP0_I18N_MAXLEN * 2];
    bool is_static;
    const char* tr = cp0_i18n_translate(str, buf, sizeof(buf), &is_static);
    if(!tr) return str;
    if(is_static) return tr;
    char* copy = strdup(buf);
    if(!copy) return str;
    char* old;
    FURI_CRITICAL_ENTER();
    old = cp0_i18n.ring[cp0_i18n.ring_pos];
    cp0_i18n.ring[cp0_i18n.ring_pos] = copy;
    cp0_i18n.ring_pos = (cp0_i18n.ring_pos + 1) % CP0_I18N_RING;
    FURI_CRITICAL_EXIT();
    free(old);
    return copy;
}

char* cp0_tr_dup(const char* str) {
    char buf[CP0_I18N_MAXLEN * 2];
    bool is_static;
    const char* tr = cp0_i18n_translate(str, buf, sizeof(buf), &is_static);
    return tr ? strdup(tr) : NULL;
}

bool cp0_i18n_debug(void) {
    return cp0_i18n.misses != NULL;
}

void cp0_i18n_note_draw(const char* str, int x, int width, int screen_width) {
    if(!cp0_i18n.misses || (x >= 0 && x + width <= screen_width)) return;
    fprintf(
        cp0_i18n.misses,
        "OVERFLOW\t%s\tx=%d w=%d\t%s\n",
        cp0_i18n.context ? cp0_i18n.context : "-",
        x,
        width,
        str);
    fflush(cp0_i18n.misses);
}
