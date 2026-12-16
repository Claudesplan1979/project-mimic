/*
 * MM_UTIL.C -- utility layer: strings, hashing, tokenizer, sparse vectors.
 *
 * INPUTS : raw text from sensors (keyboard, files, transcripts)
 * OUTPUTS: token arrays, sparse feature vectors (SVec) keyed by stem hash
 * MEMORY : SVec = 8 bytes per feature; HMap = 12 bytes per slot, load <= 0.5
 */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <math.h>
#include "mm_internal.h"

char *mm_strdup(const char *s)
{
    size_t n; char *d;
    if (!s) s = "";
    n = strlen(s);
    d = malloc(n + 1);
    memcpy(d, s, n + 1);
    return d;
}

void mm_lower(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }

void mm_trim(char *s)
{
    size_t n = strlen(s), i = 0;
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i) memmove(s, s + i, n - i + 1);
}

int mm_starts(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }

uint64_t mm_hash(const char *s)           /* FNV-1a, 64 bit */
{
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; }
    return h;
}

uint32_t mm_rand(uint32_t *st)            /* xorshift32: the "noise generator" */
{
    uint32_t x = *st ? *st : 2463534242u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *st = x;
}
double mm_frand(uint32_t *st) { return (mm_rand(st) >> 8) / 16777216.0; }

int mm_appendf(char *out, int len, int pos, const char *fmt, ...)
{
    va_list ap; int n;
    if (!out || len <= 0 || pos >= len - 1) return pos;
    va_start(ap, fmt);
    n = vsnprintf(out + pos, (size_t)(len - pos), fmt, ap);
    va_end(ap);
    if (n < 0) return pos;
    pos += n;
    return pos >= len ? len - 1 : pos;
}

void *mm_grow(void *p, int *cap, int need, size_t elem)
{
    int nc;
    if (need <= *cap) return p;
    nc = *cap ? *cap : 16;
    while (nc < need) nc *= 2;
    p = realloc(p, (size_t)nc * elem);
    if (!p) { fprintf(stderr, "MIMIC: OUT OF CORE\n"); exit(2); }
    memset((char *)p + (size_t)*cap * elem, 0, (size_t)(nc - *cap) * elem);
    *cap = nc;
    return p;
}

/* Tokenizer: words (letters, digits, inner apostrophes) and the punctuation
 * marks that carry sequence structure. capflag[i] records a leading capital. */
int mm_tokenize(const char *t, char toks[][48], int *capflag, int max)
{
    int n = 0;
    while (*t && n < max) {
        unsigned char c = (unsigned char)*t;
        if (isalnum(c)) {
            int k = 0;
            if (capflag) capflag[n] = isupper(c) ? 1 : 0;
            while (*t && (isalnum((unsigned char)*t) ||
                   ((*t == '\'' || *t == '-') && isalnum((unsigned char)t[1])))) {
                if (k < 47) toks[n][k++] = (char)tolower((unsigned char)*t);
                t++;
            }
            toks[n][k] = 0; n++;
        } else if (strchr(".!?,;:", c)) {
            if (capflag) capflag[n] = 0;
            toks[n][0] = (char)c; toks[n][1] = 0; n++; t++;
        } else t++;
    }
    return n;
}

int mm_is_word(const char *t) { return isalnum((unsigned char)t[0]); }

static const char *STOP[] = {
    "the","a","an","and","or","but","of","to","in","on","at","by","for","with",
    "as","is","are","was","were","be","been","am","it","its","that","this",
    "these","those","from","into","than","then","so","if","do","does","did",
    "has","have","had","will","would","can","could","should","there","their",
    "they","them","he","she","his","her","we","our","us","me","my","your",
    "just","very","also","about","up","out","some","any", NULL };

int mm_is_stop(const char *w)
{
    int i;
    for (i = 0; STOP[i]; i++) if (!strcmp(STOP[i], w)) return 1;
    return 0;
}

/* crude suffix stripping so "dogs", "dog" and "dogged" share one feature */
void mm_stem(const char *w, char *o)
{
    size_t n = strlen(w);
    strncpy(o, w, 47); o[47] = 0;
    if (n > 5 && !strcmp(w + n - 3, "ing")) o[n - 3] = 0;
    else if (n > 4 && !strcmp(w + n - 2, "ed")) o[n - 2] = 0;
    else if (n > 4 && !strcmp(w + n - 3, "ies")) { o[n - 3] = 'y'; o[n - 2] = 0; }
    else if (n > 4 && !strcmp(w + n - 2, "es") && strchr("sxz", w[n-3])) o[n - 2] = 0;
    else if (n > 3 && w[n - 1] == 's' && w[n - 2] != 's') o[n - 1] = 0;
    else if (n > 5 && !strcmp(w + n - 2, "ly")) o[n - 2] = 0;
}

/* ---------- hash map: uint64 -> int, open addressing ---------- */
void hm_init(HMap *h) { h->keys = NULL; h->vals = NULL; h->cap = 0; h->n = 0; }
void hm_free(HMap *h) { free(h->keys); free(h->vals); hm_init(h); }

static uint64_t fixk(uint64_t k) { return k ? k : 1; }

int hm_get(const HMap *h, uint64_t key)
{
    uint64_t i;
    if (!h->cap) return -1;
    key = fixk(key);
    for (i = key & (uint64_t)(h->cap - 1); ; i = (i + 1) & (uint64_t)(h->cap - 1)) {
        if (!h->keys[i]) return -1;
        if (h->keys[i] == key) return h->vals[i];
    }
}

static void hm_raw_put(HMap *h, uint64_t key, int val)
{
    uint64_t i;
    for (i = key & (uint64_t)(h->cap - 1); ; i = (i + 1) & (uint64_t)(h->cap - 1)) {
        if (!h->keys[i]) { h->keys[i] = key; h->vals[i] = val; h->n++; return; }
        if (h->keys[i] == key) { h->vals[i] = val; return; }
    }
}

void hm_put(HMap *h, uint64_t key, int val)
{
    key = fixk(key);
    if ((h->n + 1) * 2 > h->cap) {
        HMap g; int i;
        g.cap = h->cap ? h->cap * 2 : 64; g.n = 0;
        g.keys = calloc((size_t)g.cap, sizeof(uint64_t));
        g.vals = calloc((size_t)g.cap, sizeof(int));
        for (i = 0; i < h->cap; i++) if (h->keys[i]) hm_raw_put(&g, h->keys[i], h->vals[i]);
        free(h->keys); free(h->vals);
        *h = g;
    }
    hm_raw_put(h, key, val);
}

/* ---------- sparse feature vectors ---------- */
void sv_free(SVec *v) { free(v->f); v->f = NULL; v->n = 0; }

SVec sv_copy(const SVec *v)
{
    SVec r; r.n = v->n;
    r.f = malloc(sizeof(Feat) * (size_t)(v->n ? v->n : 1));
    if (v->n) memcpy(r.f, v->f, sizeof(Feat) * (size_t)v->n);
    return r;
}

static int featcmp(const void *a, const void *b)
{
    uint32_t x = ((const Feat *)a)->key, y = ((const Feat *)b)->key;
    return x < y ? -1 : x > y;
}

static void sv_addkey(Feat *f, int *n, int max, uint32_t key, float w)
{
    int i;
    for (i = 0; i < *n; i++) if (f[i].key == key) { f[i].w += w; return; }
    if (*n < max) { f[*n].key = key; f[*n].w = w; (*n)++; }
}

uint32_t mm_stemkey(const char *w)
{
    char st[48]; mm_stem(w, st);
    return (uint32_t)(mm_hash(st) & 0x7fffffffu);
}

/* Text -> features: content-word stems (weight 1) and word bigrams
 * (weight 0.5, high bit set) so short social phrases ("how are you")
 * still have a signature even though every word in them is common. */
void sv_from_text(Mimic *m, const char *text, SVec *out)
{
    static char toks[MM_MAXTOK][48];
    Feat buf[512]; int n = 0, nt, i, prev = -1;
    (void)m;
    nt = mm_tokenize(text, toks, NULL, MM_MAXTOK);
    for (i = 0; i < nt; i++) {
        if (!mm_is_word(toks[i])) { prev = -1; continue; }
        if (!mm_is_stop(toks[i]))   /* numbers are identifiers: they count, but less */
            sv_addkey(buf, &n, 512, mm_stemkey(toks[i]), isdigit((unsigned char)toks[i][0]) ? 0.3f : 1.0f);
        if (prev >= 0) {
            uint64_t h = mm_hash(toks[prev]) * 31u + mm_hash(toks[i]);
            sv_addkey(buf, &n, 512, (uint32_t)(h | 0x80000000u), 0.5f);
        }
        prev = i;
    }
    qsort(buf, (size_t)n, sizeof(Feat), featcmp);
    out->n = n;
    out->f = malloc(sizeof(Feat) * (size_t)(n ? n : 1));
    if (n) memcpy(out->f, buf, sizeof(Feat) * (size_t)n);
}

double mm_idf(Mimic *m, uint32_t key)
{
    int df;
    if (key & 0x80000000u) return 1.0;
    df = hm_get(&m->stemdf, key);
    if (df < 0) df = 0;
    return log(1.0 + (double)(m->ndocs + 1) / (double)(df + 1));
}

/* words_only: ignore bigram features (used for categorising, where
 * shared topic words matter more than shared phrasing) */
double sv_cosine_m(Mimic *m, const SVec *a, const SVec *b, int words_only)
{
    int i = 0, j = 0; double dot = 0, na = 0, nb = 0, w;
    for (i = 0; i < a->n; i++) { if (words_only && (a->f[i].key & 0x80000000u)) continue; w = a->f[i].w * mm_idf(m, a->f[i].key); na += w * w; }
    for (j = 0; j < b->n; j++) { if (words_only && (b->f[j].key & 0x80000000u)) continue; w = b->f[j].w * mm_idf(m, b->f[j].key); nb += w * w; }
    if (na <= 0 || nb <= 0) return 0;
    i = j = 0;
    while (i < a->n && j < b->n) {
        if (a->f[i].key == b->f[j].key) {
            double id = mm_idf(m, a->f[i].key);
            dot += a->f[i].w * b->f[j].w * id * id; i++; j++;
        } else if (a->f[i].key < b->f[j].key) i++; else j++;
    }
    return dot / sqrt(na * nb);
}
double sv_cosine(Mimic *m, const SVec *a, const SVec *b) { return sv_cosine_m(m, a, b, 0); }

static int absw_desc(const void *a, const void *b)
{
    float x = fabsf(((const Feat *)a)->w), y = fabsf(((const Feat *)b)->w);
    return x < y ? 1 : x > y ? -1 : 0;
}

/* acc += s*b, keeping at most maxn strongest features (centroid compression) */
void sv_add_scaled(SVec *acc, const SVec *b, float s, int maxn)
{
    Feat *r = malloc(sizeof(Feat) * (size_t)(acc->n + b->n + 1));
    int i = 0, j = 0, n = 0;
    while (i < acc->n || j < b->n) {
        if (j >= b->n || (i < acc->n && acc->f[i].key < b->f[j].key)) r[n++] = acc->f[i++];
        else if (i >= acc->n || b->f[j].key < acc->f[i].key) {
            r[n].key = b->f[j].key; r[n].w = b->f[j].w * s; n++; j++;
        } else { r[n].key = acc->f[i].key; r[n].w = acc->f[i].w + b->f[j].w * s; n++; i++; j++; }
    }
    if (n > maxn) {
        qsort(r, (size_t)n, sizeof(Feat), absw_desc);
        n = maxn;
        qsort(r, (size_t)n, sizeof(Feat), featcmp);
    }
    free(acc->f); acc->f = r; acc->n = n;
}

#ifdef _WIN32
/* POSIX getline for C libraries that lack it (MinGW / MSVCRT) */
ssize_t mm_getline(char **line, size_t *cap, FILE *f)
{
    size_t n = 0; int c;
    if (!*line || !*cap) { *cap = 256; *line = malloc(*cap); if (!*line) return -1; }
    while ((c = fgetc(f)) != EOF) {
        if (n + 2 > *cap) { char *p = realloc(*line, *cap * 2); if (!p) return -1; *line = p; *cap *= 2; }
        (*line)[n++] = (char)c;
        if (c == '\n') break;
    }
    if (!n) return -1;
    (*line)[n] = 0;
    return (ssize_t)n;
}

char *mm_strtok_r(char *s, const char *delim, char **save)
{
    char *end;
    if (!s) s = *save;
    s += strspn(s, delim);
    if (!*s) { *save = s; return NULL; }
    end = s + strcspn(s, delim);
    if (*end) *end++ = 0;
    *save = end;
    return s;
}
#endif
