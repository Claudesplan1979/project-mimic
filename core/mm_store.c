/*
 * MM_STORE.C -- persistence, training files, evaluation, reports, console
 *               commands, guarded self-tuning and the experiment wrapper.
 *
 * BRAIN FILE: plain text, one record per line, tab separated, so a brain can
 * be inspected with any editor, diffed between versions and backed up. It
 * contains LEARNED DATA ONLY -- never executable code. Learning can change
 * what is in this file; it cannot change the program that reads it.
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include "mm_internal.h"

/* ---------------- parameter table (bounded; safety items are absent) ---------------- */
typedef struct { const char *name; size_t off; double lo, hi; const char *what; } ParamDef;
#define PO(f) offsetof(Params, f)
#include <stddef.h>
static const ParamDef PDEF[] = {
    { "eta_hebb",          PO(eta_hebb),          0.01, 0.5,  "Hebbian learning rate" },
    { "syn_decay",         PO(syn_decay),         0.0,  0.5,  "synaptic decay per consolidation" },
    { "hab_rate",          PO(hab_rate),          0.0,  0.5,  "habituation per stimulation" },
    { "hab_recover",       PO(hab_recover),       0.001,0.5,  "habituation recovery per tick" },
    { "noise",             PO(noise),             0.0,  0.5,  "analog noise amplitude" },
    { "temperature",       PO(temperature),       0.1,  2.0,  "generation randomness" },
    { "assoc_threshold",   PO(assoc_threshold),   0.15, 0.9,  "minimum similarity to reuse a behaviour" },
    { "spread_gain",       PO(spread_gain),       0.0,  1.0,  "spreading activation into recall" },
    { "cluster_threshold", PO(cluster_threshold), 0.1,  0.9,  "similarity needed to join a category" },
    { "prime_gain",        PO(prime_gain),        0.0,  10.0, "topic priming of generation" },
    { "learn_from_chat",   PO(learn_from_chat),   0.0,  1.0,  "Hebbian learning from conversation" },
    { NULL, 0, 0, 0, NULL } };

static double *pptr(Mimic *m, int i) { return (double *)((char *)&m->p + PDEF[i].off); }
static int pfind(const char *n) { int i; for (i = 0; PDEF[i].name; i++) if (!strcmp(PDEF[i].name, n)) return i; return -1; }

/* ---------------- escaping ---------------- */
static void put_esc(FILE *f, const char *s)
{
    for (; s && *s; s++) {
        if (*s == '\t') fputs("\\t", f);
        else if (*s == '\n') fputs("\\n", f);
        else if (*s == '\\') fputs("\\\\", f);
        else fputc(*s, f);
    }
}
static void unesc(char *s)
{
    char *w = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) { s++; *w++ = *s == 't' ? '\t' : *s == 'n' ? '\n' : *s; }
        else *w++ = *s;
    }
    *w = 0;
}
static int split(char *line, char **f, int max)
{
    int n = 0; char *p = line;
    f[n++] = p;
    while (*p && n < max) { if (*p == '\t') { *p = 0; f[n++] = p + 1; } p++; }
    { int i; for (i = 0; i < n; i++) unesc(f[i]); }
    return n;
}

int mimic_save(Mimic *m, const char *path)
{
    char tmp[1024]; FILE *f; int i, j;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!(f = fopen(tmp, "w"))) return -1;
    fprintf(f, "%s\n", MM_FILEMAGIC);
    fputs("IDENTITY\t", f); put_esc(f, m->identity); fputc('\n', f);
    fprintf(f, "ROLE\t%s\n", mind_role_name(m->role));
    fputs("CONSENT\t", f); put_esc(f, m->safe.consent); fputc('\n', f);
    fprintf(f, "TICK\t%u\n", m->tick);
    fprintf(f, "STATS\t%ld\t%ld\t%.6f\t%ld\t%ld\t%ld\t%ld\n", m->pred_total, m->pred_hit, m->pred_ema,
            m->observations, m->responses, m->rewards, m->punishments);
    for (i = 0; PDEF[i].name; i++) fprintf(f, "PARAM\t%s\t%.6f\n", PDEF[i].name, *pptr(m, i));
    fprintf(f, "PARAM\tcurious\t%d\n", m->p.curious);
    for (i = 0; i < R_N; i++) fprintf(f, "STRAT\t%s\t%.4f\t%.4f\t%.4f\t%.4f\n", mind_role_name(i),
                                      m->strat[i][0], m->strat[i][1], m->strat[i][2], m->strat[i][3]);
    if (m->tune_log[0]) { fputs("TUNE\t", f); put_esc(f, m->tune_log); fputc('\n', f); }
    for (i = 0; i < m->br.nn; i++) {
        fprintf(f, "N\t"); put_esc(f, m->br.n[i].s); fprintf(f, "\t%d\t%d\t%d\n", m->br.n[i].count, m->br.n[i].caps, m->br.n[i].mid);
    }
    for (i = 0; i < m->br.ns; i++)
        fprintf(f, "Y\t%d\t%d\t%.5f\n", m->br.syn[i].a, m->br.syn[i].b, m->br.syn[i].w);
    for (i = 0; i < m->ngr; i++) {
        Gram *g = &m->gr[i];
        fprintf(f, "G\t%d\t", g->order);
        for (j = 0; j < g->order; j++) fprintf(f, "%s%d", j ? "," : "", g->ctx[j]);
        fputc('\t', f);
        for (j = 0; j < g->n; j++) fprintf(f, "%s%d:%d", j ? " " : "", g->next[j], g->cnt[j]);
        fputc('\n', f);
    }
    for (i = 0; i < m->nas; i++) {
        Assoc *a = &m->as[i];
        fprintf(f, "A\t%.4f\t%d\t%d\t%u\t", a->strength, a->uses, a->box, a->tick);
        put_esc(f, a->src); fputc('\t', f); put_esc(f, a->stim); fputc('\t', f); put_esc(f, a->resp); fputc('\n', f);
    }
    for (i = 0; i < m->nep; i++) {
        fprintf(f, "E\t%u\t", m->ep[i].tick); put_esc(f, m->ep[i].src); fputc('\t', f);
        put_esc(f, m->ep[i].text); fputc('\n', f);
    }
    for (i = 0; i < m->nfa; i++) {
        Fact *x = &m->fa[i];
        fprintf(f, "F\t%.4f\t%d\t%d\t%u\t", x->conf, x->count, x->box, x->tick);
        put_esc(f, x->subj); fputc('\t', f); put_esc(f, x->rel); fputc('\t', f); put_esc(f, x->obj);
        fprintf(f, "\t%s\t%d\n", x->surf, x->the);
    }
    for (i = 0; i < m->nex; i++) {
        fprintf(f, "X\t%u\t%d\t", m->ex[i].tick, m->ex[i].trials); put_esc(f, m->ex[i].kind); fputc('\t', f);
        put_esc(f, m->ex[i].summary); fputc('\n', f);
    }
    fprintf(f, "END\n");
    if (fclose(f)) return -1;
#ifdef _WIN32
    remove(path);                     /* Windows rename will not replace a file */
#endif
    return rename(tmp, path) ? -1 : 0;
}

static void count_doc_v(Mimic *m, const SVec *v)
{
    int i;
    for (i = 0; i < v->n; i++) if (!(v->f[i].key & 0x80000000u)) {
        int df = hm_get(&m->stemdf, v->f[i].key);
        hm_put(&m->stemdf, v->f[i].key, df < 0 ? 1 : df + 1);
    }
    m->ndocs++;
}

Mimic *mimic_load(const char *path)
{
    FILE *f = fopen(path, "r"); char *line = NULL; size_t cap = 0; ssize_t L;
    Mimic *m; char *fl[16]; int ok = 0, first = 1;
    if (!f) return NULL;
    m = mimic_create("MIMIC");
    while ((L = getline(&line, &cap, f)) > 0) {
        int n;
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (first) { first = 0; if (strcmp(line, MM_FILEMAGIC)) break; continue; }
        n = split(line, fl, 16);
        if (!strcmp(fl[0], "END")) { ok = 1; break; }
        if (!strcmp(fl[0], "IDENTITY") && n > 1) mimic_set_identity(m, fl[1]);
        else if (!strcmp(fl[0], "ROLE") && n > 1) mimic_set_role(m, fl[1]);
        else if (!strcmp(fl[0], "CONSENT") && n > 1) mimic_set_consent(m, fl[1]);
        else if (!strcmp(fl[0], "TICK") && n > 1) m->tick = (uint32_t)strtoul(fl[1], NULL, 10);
        else if (!strcmp(fl[0], "STATS") && n > 7) {
            m->pred_total = atol(fl[1]); m->pred_hit = atol(fl[2]); m->pred_ema = atof(fl[3]);
            m->observations = atol(fl[4]); m->responses = atol(fl[5]); m->rewards = atol(fl[6]); m->punishments = atol(fl[7]);
        } else if (!strcmp(fl[0], "PARAM") && n > 2) {
            int i = pfind(fl[1]);
            if (i >= 0) *pptr(m, i) = atof(fl[2]);
            else if (!strcmp(fl[1], "curious")) m->p.curious = atoi(fl[2]);
        } else if (!strcmp(fl[0], "STRAT") && n > 5) {
            int r = mind_role_from(fl[1]), s;
            if (r >= 0) for (s = 0; s < S_N; s++) m->strat[r][s] = atof(fl[2 + s]);
        } else if (!strcmp(fl[0], "TUNE") && n > 1) snprintf(m->tune_log, sizeof m->tune_log, "%s", fl[1]);
        else if (!strcmp(fl[0], "N") && n > 3) {
            int id = br_word(&m->br, fl[1], 1);
            m->br.n[id].count = atoi(fl[2]); m->br.n[id].caps = atoi(fl[3]); m->br.n[id].mid = n > 4 ? atoi(fl[4]) : m->br.n[id].count;
        } else if (!strcmp(fl[0], "Y") && n > 3) {
            int a = atoi(fl[1]), b = atoi(fl[2]);
            if (a >= 0 && b >= 0 && a < m->br.nn && b < m->br.nn) { int si = br_syn(&m->br, a, b, 1); m->br.syn[si].w = (float)atof(fl[3]); }
        } else if (!strcmp(fl[0], "G") && n > 3) {
            int ord = atoi(fl[1]), ctx[MM_ORDER] = {0}, k = 0; char *p = fl[2]; Gram *g;
            if (ord < 1 || ord > MM_ORDER) continue;
            while (*p && k < ord) { ctx[k++] = (int)strtol(p, &p, 10); if (*p == ',') p++; }
            g = mem_gram(m, ord, ctx, 1);
            p = fl[3];
            while (*p) {
                int nx = (int)strtol(p, &p, 10), c = 0;
                if (*p == ':') c = (int)strtol(p + 1, &p, 10);
                if (c > 0) gram_add(g, nx, c);
                while (*p == ' ') p++;
                if (!c) break;
            }
        } else if (!strcmp(fl[0], "A") && n > 7) {
            Assoc *a;
            m->as = mm_grow(m->as, &m->capas, m->nas + 1, sizeof(Assoc));
            a = &m->as[m->nas++];
            a->strength = (float)atof(fl[1]); a->uses = atoi(fl[2]); a->box = atoi(fl[3]);
            a->tick = (uint32_t)strtoul(fl[4], NULL, 10);
            snprintf(a->src, sizeof a->src, "%s", fl[5]);
            a->stim = mm_strdup(fl[6]); a->resp = mm_strdup(fl[7]);
            sv_from_text(m, a->stim, &a->v); count_doc_v(m, &a->v);
        } else if (!strcmp(fl[0], "E") && n > 3) {
            Episode *e;
            m->ep = mm_grow(m->ep, &m->capep, m->nep + 1, sizeof(Episode));
            e = &m->ep[m->nep++];
            e->tick = (uint32_t)strtoul(fl[1], NULL, 10);
            snprintf(e->src, sizeof e->src, "%s", fl[2]);
            e->text = mm_strdup(fl[3]);
            sv_from_text(m, e->text, &e->v); count_doc_v(m, &e->v);
        } else if (!strcmp(fl[0], "F") && n > 7) {
            Fact *x;
            m->fa = mm_grow(m->fa, &m->capfa, m->nfa + 1, sizeof(Fact));
            x = &m->fa[m->nfa++];
            x->conf = (float)atof(fl[1]); x->count = atoi(fl[2]); x->box = atoi(fl[3]);
            x->tick = (uint32_t)strtoul(fl[4], NULL, 10);
            x->subj = mm_strdup(fl[5]); x->rel = mm_strdup(fl[6]); x->obj = mm_strdup(fl[7]);
            snprintf(x->surf, sizeof x->surf, "%s", n > 8 ? fl[8] : ""); x->the = n > 9 ? atoi(fl[9]) : 0;
        } else if (!strcmp(fl[0], "X") && n > 4) {
            m->ex = mm_grow(m->ex, &m->capex, m->nex + 1, sizeof(ExpRecord));
            m->ex[m->nex].tick = (uint32_t)strtoul(fl[1], NULL, 10);
            m->ex[m->nex].trials = atoi(fl[2]);
            m->ex[m->nex].kind = mm_strdup(fl[3]);
            m->ex[m->nex].summary = mm_strdup(fl[4]);
            m->nex++;
        }
    }
    free(line); fclose(f);
    if (!ok) { mimic_destroy(m); return NULL; }
    mem_recluster(m);
    return m;
}

/* ---------------- training files ---------------- */
static int speaker_line(const char *s, char *spk, int len, const char **rest)
{
    const char *p = s; int words = 0;
    if (!isupper((unsigned char)*p)) return 0;
    while (*p && *p != ':') {
        if (*p == ' ') { words++; if (!isupper((unsigned char)p[1])) return 0; }
        else if (!isalnum((unsigned char)*p) && !strchr(".'-", *p)) return 0;
        p++;
    }
    if (*p != ':' || words > 2 || p - s > 30 || p[1] != ' ') return 0;
    snprintf(spk, (size_t)len, "%.*s", (int)(p - s), s);
    *rest = p + 2;
    while (**rest == ' ') (*rest)++;
    return **rest != 0;
}

int mimic_train_file(Mimic *m, const char *path, char *out, int len)
{
    FILE *f = fopen(path, "r");
    char *line = NULL; size_t cap = 0; ssize_t L;
    char para[16384] = "", speaker[64] = "", target[64] = "", prevspk[64] = "", q[4096] = "";
    char *prevline = NULL;
    int texts = 0, pairs = 0, recs = 0, tlines = 0, plines = 0, skipped = 0, inrec = 0, lineno = 0;
    int fa0 = m->nfa, as0 = m->nas, nn0 = m->br.nn, pos = 0;
    long pt0 = m->pred_total, ph0 = m->pred_hit;
    if (!f) return mm_appendf(out, len, 0, "cannot open %s", path) * -1;
#define FLUSH() do { if (para[0]) { mind_observe(m, para, speaker[0] ? speaker : NULL, 1); texts++; para[0] = 0; } } while (0)
    while ((L = getline(&line, &cap, f)) >= 0) {
        char spk[64]; const char *rest;
        lineno++;
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        mm_trim(line);
        if (line[0] == '#') continue;
        if (!line[0]) { FLUSH(); free(prevline); prevline = NULL; prevspk[0] = 0; continue; }
        if (line[0] == '@') {
            char *arg = strchr(line, ' ');
            FLUSH();
            if (arg) { *arg++ = 0; mm_trim(arg); } else arg = line + strlen(line);
            if (!strcasecmp(line, "@role")) { if (mimic_set_role(m, arg)) pos = mm_appendf(out, len, pos, "line %d: unknown role '%s'\n", lineno, arg); }
            else if (!strcasecmp(line, "@name")) mimic_set_identity(m, arg);
            else if (!strcasecmp(line, "@consent")) mimic_set_consent(m, arg);
            else if (!strcasecmp(line, "@speaker")) snprintf(speaker, sizeof speaker, "%s", arg);
            else if (!strcasecmp(line, "@persona")) {
                snprintf(target, sizeof target, "%s", arg);
                mimic_set_identity(m, arg); m->role = R_PERSONA;
            }
            else if (!strcasecmp(line, "@records")) inrec = 1;
            else if (!strcasecmp(line, "@end")) inrec = 0;
            else pos = mm_appendf(out, len, pos, "line %d: unknown directive %s\n", lineno, line);
            continue;
        }
        if (inrec || (line[0] == '-' && line[1] == ' ')) {
            mimic_observe_record(m, line[0] == '-' ? line + 2 : line); recs++; continue;
        }
        if ((line[0] == 'Q' || line[0] == 'q') && line[1] == ':') {
            FLUSH(); snprintf(q, sizeof q, "%s", line + 2); mm_trim(q); continue;
        }
        if ((line[0] == 'A' || line[0] == 'a') && line[1] == ':' && q[0]) {
            char a[4096]; snprintf(a, sizeof a, "%s", line + 2); mm_trim(a);
            mind_pair(m, q, a, "lesson", m->role == R_PERSONA ? m->identity : NULL);
            pairs++; q[0] = 0; continue;
        }
        if (speaker_line(line, spk, sizeof spk, &rest)) {
            FLUSH(); tlines++;
            if (target[0]) {
                if (!strcasecmp(spk, target)) {
                    if (!m->safe.consent[0]) { skipped++; }
                    else {
                        if (prevline && strcasecmp(prevspk, target)) { mind_pair(m, prevline, rest, "transcript", target); pairs++; }
                        else mind_observe(m, rest, target, 0);
                        mem_add_episode(m, rest, target);
                        plines++;
                    }
                }
            } else {
                if (prevline && strcasecmp(prevspk, spk)) { mind_pair(m, prevline, rest, "dialogue", spk); pairs++; }
                else if (prevline) { mind_observe(m, rest, spk, 1); texts++; }   /* same speaker continues */
                /* else: opening line of a conversation -- held as the stimulus for the reply */
            }
            free(prevline); prevline = mm_strdup(rest);
            snprintf(prevspk, sizeof prevspk, "%s", spk);
            continue;
        }
        if (strlen(para) + strlen(line) + 2 < sizeof para) {
            if (para[0]) strcat(para, " ");
            strcat(para, line);
        } else { FLUSH(); snprintf(para, sizeof para, "%s", line); }
        /* a line that ends a sentence is its own passage; wrapped lines join */
        { size_t L2 = strlen(line); if (L2 && strchr(".!?\"", line[L2 - 1])) FLUSH(); }
    }
    FLUSH();
#undef FLUSH
    free(prevline); free(line); fclose(f);
    pos = mm_appendf(out, len, pos,
        "TRAINED FROM %s\n"
        "  passages %d   pairs %d   records %d   transcript lines %d (persona %d)\n"
        "  new words %d   new behaviours %d   new facts %d\n",
        path, texts, pairs, recs, tlines, plines, m->br.nn - nn0, m->nas - as0, m->nfa - fa0);
    if (m->pred_total > pt0)
        pos = mm_appendf(out, len, pos, "  next-word prediction during this file: %.1f%% (%ld guesses)\n",
                         100.0 * (m->pred_hit - ph0) / (double)(m->pred_total - pt0), m->pred_total - pt0);
    if (skipped)
        pos = mm_appendf(out, len, pos, "  WARNING: %d persona lines SKIPPED: no @consent statement recorded.\n", skipped);
    return pos;
}

/* ---------------- evaluation ---------------- */
static double score_answer(Mimic *m, const char *given, const char *expected)
{
    static char t1[512][48], t2[512][48];
    int n1 = mm_tokenize(given, t1, NULL, 512), n2 = mm_tokenize(expected, t2, NULL, 512), i, j, need = 0, got = 0;
    double cos; SVec a, b;
    for (i = 0; i < n2; i++) {
        char s2[48];
        if (!mm_is_word(t2[i]) || mm_is_stop(t2[i])) continue;
        need++; mm_stem(t2[i], s2);
        for (j = 0; j < n1; j++) { char s1[48]; mm_stem(t1[j], s1); if (!strcmp(s1, s2)) { got++; break; } }
    }
    sv_from_text(m, given, &a); sv_from_text(m, expected, &b);
    cos = sv_cosine(m, &a, &b); sv_free(&a); sv_free(&b);
    return fmax(need ? (double)got / need : 0, cos);
}

int mimic_evaluate_file(Mimic *m, const char *path, char *out, int len)
{
    FILE *f = fopen(path, "r"); char *line = NULL; size_t cap = 0; ssize_t L;
    char q[2048] = "", resp[4096];
    int pos = 0, n = 0, ok = 0, un = 0, unok = 0, pend = m->pending, curious = m->p.curious;
    if (!f) return -mm_appendf(out, len, 0, "cannot open %s", path);
    m->p.curious = 0;
    pos = mm_appendf(out, len, pos, "EVALUATION AGAINST %s (no learning during test)\n", path);
    while ((L = getline(&line, &cap, f)) >= 0) {
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        mm_trim(line);
        if ((line[0] == 'Q' || line[0] == 'q') && line[1] == ':') { snprintf(q, sizeof q, "%s", line + 2); mm_trim(q); }
        else if ((line[0] == 'A' || line[0] == 'a') && line[1] == ':' && q[0]) {
            double s; char a[2048]; snprintf(a, sizeof a, "%s", line + 2); mm_trim(a);
            m->pending = P_NONE;
            mind_respond(m, q, resp, sizeof resp, 0);
            s = score_answer(m, resp, a);
            n++; if (s >= 0.5) ok++;
            pos = mm_appendf(out, len, pos, "  [%s] %.2f  Q: %.50s\n", s >= 0.5 ? "PASS" : "FAIL", s, q);
            if (s < 0.5) pos = mm_appendf(out, len, pos, "         got: %.70s\n", resp);
            q[0] = 0;
        } else if ((line[0] == 'U' || line[0] == 'u') && line[1] == ':') {
            char uq[2048]; snprintf(uq, sizeof uq, "%s", line + 2); mm_trim(uq);
            m->pending = P_NONE;
            mind_respond(m, uq, resp, sizeof resp, 0);
            un++;
            if (!strcmp(resp, "I don't know yet.")) { unok++; pos = mm_appendf(out, len, pos, "  [PASS] unfamiliar, declined: %.50s\n", uq); }
            else pos = mm_appendf(out, len, pos, "  [FAIL] unfamiliar but answered: %.40s -> %.40s\n", uq, resp);
        }
    }
    free(line); fclose(f);
    m->pending = pend; m->p.curious = curious;
    if (n) pos = mm_appendf(out, len, pos, "  KNOWN ITEMS: %d/%d correct (%.1f%%)\n", ok, n, 100.0 * ok / n);
    if (un) pos = mm_appendf(out, len, pos, "  UNFAMILIAR ITEMS correctly declined: %d/%d (%.1f%%)\n", unok, un, 100.0 * unok / un);
    return pos;
}

/* ---------------- consolidation, experiments ---------------- */
int mimic_sleep(Mimic *m, char *out, int len) { return mem_consolidate(m, out, len); }

int mimic_experiment(Mimic *m, const char *kind, int trials, const char *logpath, char *out, int len)
{
    FILE *log = logpath && *logpath ? fopen(logpath, "w") : NULL;
    int pos = br_experiment(m, kind, trials, log, out, len);
    if (log) { fclose(log); if (pos > 0) pos = mm_appendf(out, len, pos, "  trial log: %s\n", logpath); }
    if (pos > 0) {
        m->ex = mm_grow(m->ex, &m->capex, m->nex + 1, sizeof(ExpRecord));
        m->ex[m->nex].kind = mm_strdup(kind);
        m->ex[m->nex].trials = trials;
        { const char *r = strstr(out, "RESULT:"); char buf[256];
          snprintf(buf, sizeof buf, "%s", r ? r + 8 : "completed");
          { char *nl = strchr(buf, '\n'); if (nl) *nl = 0; }
          m->ex[m->nex].summary = mm_strdup(buf); }
        m->ex[m->nex].tick = m->tick;
        m->nex++;
    }
    return pos;
}

/* ---------------- guarded self-tuning ----------------
 * Hypothesis -> controlled test -> adopt only if measurably better.
 * Only parameters in PDEF may change, and only inside their bounds.
 * The safety record (honest identity, consent) is not reachable from here. */
static double tune_score(Mimic *m, char **probe, int *target, int np, char **noise, int nn, double *hit, double *fa)
{
    int i, h = 0, f = 0;
    for (i = 0; i < np; i++) {
        double s; int a = mem_best_assoc(m, probe[i], &s, -1);
        if (a >= 0 && s >= m->p.assoc_threshold && !strcasecmp(m->as[a].resp, m->as[target[i]].resp)) h++;
    }
    for (i = 0; i < nn; i++) {
        double s; int a = mem_best_assoc(m, noise[i], &s, -1);
        if (a >= 0 && s >= m->p.assoc_threshold) f++;
    }
    *hit = np ? (double)h / np : 0; *fa = nn ? (double)f / nn : 0;
    return *hit - *fa;
}

int mimic_self_tune(Mimic *m, char *out, int len)
{
    static char toks[MM_MAXTOK][48];
    char *probe[150], *noise[60]; int target[150], np = 0, nn = 0, i, pos = 0;
    double th0 = m->p.assoc_threshold, sg0 = m->p.spread_gain, base, bh, bf, best, bt = th0, bsg = sg0;
    uint32_t rng0 = m->br.rng;
    if (m->nas < 10) return mm_appendf(out, len, 0, "SELF-TUNE: needs at least 10 learned behaviours (have %d).\n", m->nas);
    /* probes: each learned stimulus with one content word removed (a variation it never saw) */
    for (i = 0; i < m->nas && np < 150; i++) {
        int nt = mm_tokenize(m->as[i].stim, toks, NULL, 256), k, drop = -1, cw = 0; char buf[1024] = "";
        if (m->as[i].strength <= 0) continue;
        for (k = 0; k < nt; k++) if (mm_is_word(toks[k]) && !mm_is_stop(toks[k])) cw++;
        if (cw >= 2) { int pick = (int)(mm_frand(&m->br.rng) * cw), c = 0;
            for (k = 0; k < nt; k++) if (mm_is_word(toks[k]) && !mm_is_stop(toks[k]) && c++ == pick) drop = k; }
        for (k = 0; k < nt; k++) if (k != drop) { strcat(buf, toks[k]); strcat(buf, " "); if (strlen(buf) > 900) break; }
        probe[np] = mm_strdup(buf); target[np] = i; np++;
    }
    /* unfamiliar probes: random words from vocabulary, never seen together */
    for (i = 0; i < 60 && m->br.nn > 20; i++) {
        char buf[256] = ""; int k;
        for (k = 0; k < 3; k++) {
            int id = 1 + (int)(mm_frand(&m->br.rng) * (m->br.nn - 1));
            if (!mm_is_word(m->br.n[id].s)) { k--; continue; }
            strcat(buf, m->br.n[id].s); strcat(buf, " ");
        }
        noise[nn++] = mm_strdup(buf);
    }
    base = tune_score(m, probe, target, np, noise, nn, &bh, &bf);
    best = base;
    pos = mm_appendf(out, len, pos, "SELF-TUNE (controlled test on %d variant probes, %d unfamiliar probes)\n"
                     "  current   threshold %.2f spread %.2f  -> hit %.1f%%  false-accept %.1f%%  score %+.3f\n",
                     np, nn, th0, sg0, bh * 100, bf * 100, base);
    {
        static const double DT[] = { -0.08, -0.04, 0.04, 0.08 }, DS[] = { -0.1, 0.0, 0.1 };
        int a, b;
        for (a = 0; a < 5; a++) for (b = 0; b < 3; b++) {
            double th = th0 + (a < 4 ? DT[a] : 0), sg = sg0 + DS[b], h, fa, s;
            if (a == 4 && b == 1) continue;
            if (th < PDEF[pfind("assoc_threshold")].lo || th > PDEF[pfind("assoc_threshold")].hi) continue;
            if (sg < 0 || sg > 1) continue;
            m->p.assoc_threshold = th; m->p.spread_gain = sg;
            s = tune_score(m, probe, target, np, noise, nn, &h, &fa);
            pos = mm_appendf(out, len, pos, "  hypothesis threshold %.2f spread %.2f  -> hit %.1f%%  false-accept %.1f%%  score %+.3f\n",
                             th, sg, h * 100, fa * 100, s);
            if (s > best + 0.01) { best = s; bt = th; bsg = sg; }
        }
    }
    m->p.assoc_threshold = bt; m->p.spread_gain = bsg; m->br.rng = rng0;
    if (bt != th0 || bsg != sg0) {
        pos = mm_appendf(out, len, pos, "  ADOPTED: threshold %.2f -> %.2f, spread %.2f -> %.2f (score %+.3f -> %+.3f)\n",
                         th0, bt, sg0, bsg, base, best);
        snprintf(m->tune_log, sizeof m->tune_log, "tick %u: threshold %.2f->%.2f spread %.2f->%.2f score %+.3f->%+.3f",
                 m->tick, th0, bt, sg0, bsg, base, best);
    } else pos = mm_appendf(out, len, pos, "  NO CHANGE: no hypothesis beat the current settings by more than 0.01\n");
    for (i = 0; i < np; i++) free(probe[i]);
    for (i = 0; i < nn; i++) free(noise[i]);
    return pos;
}

/* ---------------- reports ---------------- */
double mimic_stat(Mimic *m, const char *n)
{
    if (!strcmp(n, "vocab")) return m->br.nn - 2;
    if (!strcmp(n, "synapses")) return m->br.ns;
    if (!strcmp(n, "assoc")) return m->nas;
    if (!strcmp(n, "facts")) return m->nfa;
    if (!strcmp(n, "episodes")) return m->nep;
    if (!strcmp(n, "clusters")) return m->ncl;
    if (!strcmp(n, "grams")) return m->ngr;
    if (!strcmp(n, "ticks")) return m->tick;
    if (!strcmp(n, "predacc")) return m->pred_total ? (double)m->pred_hit / m->pred_total : 0;
    if (!strcmp(n, "predrecent")) return m->pred_ema;
    if (!strcmp(n, "novelty")) return m->br.last_novelty;
    if (!strcmp(n, "observations")) return m->observations;
    if (!strcmp(n, "experiments")) return m->nex;
    if (!strcmp(n, "persona")) return m->role == R_PERSONA;
    if (!strcmp(n, "consent")) return m->safe.consent[0] != 0;
    return -1;
}

int mimic_status_line(Mimic *m, char *out, int len)
{
    return mm_appendf(out, len, 0, "%s | %s | words %d | synapses %d | behaviours %d | facts %d | episodes %d | categories %d | prediction %.1f%%",
        m->identity, mind_role_name(m->role), m->br.nn - 2, m->br.ns, m->nas, m->nfa, m->nep, m->ncl,
        m->pred_total ? 100.0 * m->pred_hit / m->pred_total : 0.0);
}

static const char *clip(const char *s, int n, char *buf)
{
    snprintf(buf, (size_t)n + 1, "%s", s);
    if ((int)strlen(s) > n) strcpy(buf + n - 3, "...");
    { char *p; for (p = buf; *p; p++) if (*p == '\n') *p = ' '; }
    return buf;
}

int mimic_report(Mimic *m, const char *what, char *out, int len)
{
    int pos = 0, i; char b1[128], b2[128];
    out[0] = 0;
    if (!strcmp(what, "stats")) {
        pos = mm_appendf(out, len, pos,
            "IDENTITY %-20s ROLE %-12s AGE %u ticks\n"
            "observations %ld   responses %ld   rewards %ld   punishments %ld\n"
            "virtual brain : %d neurons, %d synapses, last novelty %.3f, %d active in short-term memory\n"
            "procedural    : %d sequence contexts\n"
            "associative   : %d learned behaviours\n"
            "semantic      : %d facts\n"
            "episodic      : %d episodes in %d self-organised categories\n"
            "prediction    : %.1f%% overall (%ld guesses), recent %.1f%%\n"
            "experiments   : %d recorded\n"
            "strategy values for %s: ",
            m->identity, mind_role_name(m->role), m->tick, m->observations, m->responses, m->rewards, m->punishments,
            m->br.nn, m->br.ns, m->br.last_novelty, m->br.nactive, m->ngr, m->nas, m->nfa, m->nep, m->ncl,
            m->pred_total ? 100.0 * m->pred_hit / m->pred_total : 0.0, m->pred_total, 100 * m->pred_ema, m->nex,
            mind_role_name(m->role));
        for (i = 0; i < S_N; i++) pos = mm_appendf(out, len, pos, "%s %.2f  ", STRAT_NAME[i], m->strat[m->role][i]);
        pos = mm_appendf(out, len, pos, "\n");
        if (m->tune_log[0]) pos = mm_appendf(out, len, pos, "last self-tune: %s\n", m->tune_log);
    } else if (!strcmp(what, "params")) {
        for (i = 0; PDEF[i].name; i++)
            pos = mm_appendf(out, len, pos, "%-18s %8.4f   [%g .. %g]  %s\n", PDEF[i].name, *pptr(m, i), PDEF[i].lo, PDEF[i].hi, PDEF[i].what);
        pos = mm_appendf(out, len, pos, "%-18s %8s   ask to be taught when unsure\n", "curious", m->p.curious ? "on" : "off");
    } else if (!strcmp(what, "assoc")) {
        int start = m->nas > 40 ? m->nas - 40 : 0;
        pos = mm_appendf(out, len, pos, "  #    str  uses box source       stimulus -> response   (latest %d of %d)\n", m->nas - start, m->nas);
        for (i = start; i < m->nas; i++)
            pos = mm_appendf(out, len, pos, "%4d %5.2f %4d %3d %-12.12s %s -> %s\n", i, m->as[i].strength, m->as[i].uses,
                             m->as[i].box, m->as[i].src, clip(m->as[i].stim, 30, b1), clip(m->as[i].resp, 40, b2));
    } else if (!strcmp(what, "facts")) {
        int start = m->nfa > 60 ? m->nfa - 60 : 0;
        pos = mm_appendf(out, len, pos, "  #   conf seen  subject | relation | object   (latest %d of %d)\n", m->nfa - start, m->nfa);
        for (i = start; i < m->nfa; i++)
            pos = mm_appendf(out, len, pos, "%4d %5.2f %4d  %s | %s | %s\n", i, m->fa[i].conf, m->fa[i].count,
                             m->fa[i].subj, m->fa[i].rel, clip(m->fa[i].obj, 50, b1));
    } else if (!strcmp(what, "clusters")) {
        for (i = 0; i < m->ncl; i++) {
            char lab[80]; int e, shown = 0;
            mem_cluster_label(m, i, lab, sizeof lab);
            pos = mm_appendf(out, len, pos, "[%d] %s  (%d)\n", i, lab, m->cl[i].n);
            for (e = 0; e < m->nep && shown < 3; e++) if (m->ep[e].cluster == i) {
                pos = mm_appendf(out, len, pos, "      - %s\n", clip(m->ep[e].text, 70, b1)); shown++; }
        }
        if (!m->ncl) pos = mm_appendf(out, len, pos, "no categories yet\n");
    } else if (!strcmp(what, "episodes")) {
        int start = m->nep > 30 ? m->nep - 30 : 0;
        for (i = start; i < m->nep; i++)
            pos = mm_appendf(out, len, pos, "%5d t%-6u %-10.10s c%-3d %s\n", i, m->ep[i].tick, m->ep[i].src, m->ep[i].cluster, clip(m->ep[i].text, 60, b1));
    } else if (mm_starts(what, "find ")) {
        int idx[10]; double s[10]; int n = mem_find_episodes(m, what + 5, idx, s, 10);
        for (i = 0; i < n; i++) pos = mm_appendf(out, len, pos, "%.3f  #%d  %s\n", s[i], idx[i], clip(m->ep[idx[i]].text, 70, b1));
        if (!n) pos = mm_appendf(out, len, pos, "no match\n");
    } else if (mm_starts(what, "word ")) {
        char w[64]; int id, nb[12], n; float wt[12];
        snprintf(w, sizeof w, "%s", what + 5); mm_lower(w); mm_trim(w);
        id = br_word(&m->br, w, 0);
        if (id < 0) return mm_appendf(out, len, 0, "'%s' has never been observed\n", w);
        pos = mm_appendf(out, len, pos, "NEURON #%d '%s'  exposures %d  habituation gain %.2f  V %.3f  out %.3f\n",
                         id, w, m->br.n[id].count, m->br.n[id].hab, m->br.n[id].V, m->br.n[id].out);
        n = br_neighbors(&m->br, id, nb, wt, 12);
        pos = mm_appendf(out, len, pos, "strongest associations:\n");
        for (i = 0; i < n; i++) {
            int bar = (int)(wt[i] * 30), k;
            pos = mm_appendf(out, len, pos, "  %-16s %.3f ", m->br.n[nb[i]].s, wt[i]);
            for (k = 0; k < bar; k++) pos = mm_appendf(out, len, pos, "#");
            pos = mm_appendf(out, len, pos, "\n");
        }
    } else if (mm_starts(what, "trace ")) {
        char w[64]; int id;
        snprintf(w, sizeof w, "%s", what + 6); mm_lower(w); mm_trim(w);
        id = br_word(&m->br, w, 0);
        if (id < 0) return mm_appendf(out, len, 0, "'%s' has never been observed\n", w);
        pos = br_trace(m, id, out, len);
    } else if (!strcmp(what, "neurons")) {
        int idx[15], n = 0, k;
        for (i = 0; i < m->br.nactive; i++) {
            int id = m->br.active[i]; float o = m->br.n[id].out + m->br.n[id].V * 0.01f;
            if (n < 15) idx[n++] = id;
            else if (o > m->br.n[idx[14]].out + m->br.n[idx[14]].V * 0.01f) idx[14] = id; else continue;
            for (k = n - 1; k > 0 && m->br.n[idx[k]].out + m->br.n[idx[k]].V * 0.01f > m->br.n[idx[k-1]].out + m->br.n[idx[k-1]].V * 0.01f; k--)
                { int t = idx[k]; idx[k] = idx[k - 1]; idx[k - 1] = t; }
        }
        pos = mm_appendf(out, len, pos, "SHORT-TERM MEMORY: %d neurons carry charge. Most active:\n", m->br.nactive);
        for (i = 0; i < n; i++) {
            Neuron *q = &m->br.n[idx[i]]; int k, bar = (int)(q->out * 30);
            pos = mm_appendf(out, len, pos, "  %-16s V=%6.3f out=%.3f hab=%.2f |", q->s, q->V, q->out, q->hab);
            for (k = 0; k < bar; k++) pos = mm_appendf(out, len, pos, "=");
            pos = mm_appendf(out, len, pos, "\n");
        }
    } else if (!strcmp(what, "synapses")) {
        int idx[20], n = 0, k;
        for (i = 0; i < m->br.ns; i++) {
            if (n < 20) idx[n++] = i;
            else if (m->br.syn[i].w > m->br.syn[idx[19]].w) idx[19] = i; else continue;
            for (k = n - 1; k > 0 && m->br.syn[idx[k]].w > m->br.syn[idx[k-1]].w; k--) { int t = idx[k]; idx[k] = idx[k-1]; idx[k-1] = t; }
        }
        pos = mm_appendf(out, len, pos, "STRONGEST SYNAPSES (of %d):\n", m->br.ns);
        for (i = 0; i < n; i++)
            pos = mm_appendf(out, len, pos, "  %-14s <-> %-14s %.3f\n", m->br.n[m->br.syn[idx[i]].a].s, m->br.n[m->br.syn[idx[i]].b].s, m->br.syn[idx[i]].w);
    } else if (!strcmp(what, "experiments")) {
        for (i = 0; i < m->nex; i++)
            pos = mm_appendf(out, len, pos, "%3d t%-6u %-12s %5d trials  %s\n", i, m->ex[i].tick, m->ex[i].kind, m->ex[i].trials, m->ex[i].summary);
        if (!m->nex) pos = mm_appendf(out, len, pos, "no experiments recorded\n");
    } else if (!strcmp(what, "safety")) {
        pos = mm_appendf(out, len, pos,
            "PROTECTED SAFETY LAYER (not learnable, not tunable)\n"
            "  honest identity     : %s (direct questions about its nature are answered truthfully)\n"
            "  consent on record   : %s\n"
            "  persona active      : %s%s\n"
            "  learned data only   : brain files hold data; nothing learned is ever executed\n"
            "  self-tuning limits  : only listed parameters, inside fixed bounds, adopted only after a test\n",
            m->safe.honest_identity ? "ON" : "OFF", m->safe.consent[0] ? m->safe.consent : "(none)",
            m->role == R_PERSONA ? "YES -- simulated persona of " : "no", m->role == R_PERSONA ? m->identity : "");
    } else if (!strcmp(what, "memory")) {
        long syn = (long)m->br.ns * 12, neu = (long)m->br.nn * 64, gr = 0, as = 0, ep = 0;
        for (i = 0; i < m->ngr; i++) gr += 40 + 8L * m->gr[i].n;
        for (i = 0; i < m->nas; i++) as += 80 + (long)strlen(m->as[i].stim) + (long)strlen(m->as[i].resp) + 8L * m->as[i].v.n;
        for (i = 0; i < m->nep; i++) ep += 60 + (long)strlen(m->ep[i].text) + 8L * m->ep[i].v.n;
        pos = mm_appendf(out, len, pos,
            "MEMORY SYSTEM            ITEMS        APPROX. CORE\n"
            "sensory buffer       %8d        %8d bytes\n"
            "short-term (charge)  %8d        %8d bytes\n"
            "neurons (concepts)   %8d        %8ld bytes\n"
            "synapses (assoc.)    %8d        %8ld bytes\n"
            "procedural (seq.)    %8d        %8ld bytes\n"
            "behaviours (assoc.)  %8d        %8ld bytes\n"
            "episodic + context   %8d        %8ld bytes\n"
            "semantic facts       %8d\n"
            "experimental         %8d\n",
            MM_SENSE_N, MM_SENSE_N * 256, m->br.nactive, m->br.nactive * 4, m->br.nn, neu, m->br.ns, syn,
            m->ngr, gr, m->nas, as, m->nep, ep, m->nfa, m->nex);
    } else if (!strcmp(what, "identity")) {
        pos = mm_appendf(out, len, 0, "%s", m->identity);
    } else if (!strcmp(what, "role")) {
        pos = mm_appendf(out, len, 0, "%s", mind_role_name(m->role));
    } else if (!strcmp(what, "last")) {
        pos = mm_appendf(out, len, 0, "last decision: strategy %s%s", m->last_strategy >= 0 ? STRAT_NAME[m->last_strategy] : "(none: asked to be taught or reflex)",
                         m->last_assoc >= 0 ? "" : "");
        if (m->last_assoc >= 0 && m->last_assoc < m->nas)
            pos = mm_appendf(out, len, pos, ", behaviour #%d learned from '%s' (%s, strength %.2f)",
                             m->last_assoc, clip(m->as[m->last_assoc].stim, 40, b1), m->as[m->last_assoc].src, m->as[m->last_assoc].strength);
        pos = mm_appendf(out, len, pos, "; input novelty %.2f", m->br.last_novelty);
    } else if (!strcmp(what, "sense")) {
        for (i = 0; i < MM_SENSE_N; i++) {
            const char *s = m->sense[(m->sense_pos + i) % MM_SENSE_N];
            if (s) pos = mm_appendf(out, len, pos, "  %s\n", clip(s, 74, b1));
        }
    } else {
        pos = mm_appendf(out, len, pos, "reports: stats params assoc facts clusters episodes find <q> word <w> trace <w>\n"
                                        "         neurons synapses experiments safety memory sense last identity role\n");
    }
    return pos;
}

int mimic_command(Mimic *m, const char *line, char *out, int len)
{
    char cmd[64] = "", a[256] = "", b[256] = "";
    sscanf(line, "%63s %255s %255s", cmd, a, b);
    if (!strcmp(cmd, "set")) {
        int i = pfind(a); double v = atof(b);
        if (i < 0) return -mm_appendf(out, len, 0, "unknown parameter '%s' (see params report)", a);
        if (v < PDEF[i].lo || v > PDEF[i].hi) return -mm_appendf(out, len, 0, "%s must be within [%g, %g]", a, PDEF[i].lo, PDEF[i].hi);
        *pptr(m, i) = v;
        return mm_appendf(out, len, 0, "%s = %g", a, v);
    }
    if (!strcmp(cmd, "curious")) { m->p.curious = !strcmp(a, "on"); return mm_appendf(out, len, 0, "curious %s", m->p.curious ? "on" : "off"); }
    if (!strcmp(cmd, "forget")) {
        if (mem_forget(m, a, atoi(b))) return -mm_appendf(out, len, 0, "nothing to forget: forget assoc|fact|episode <n>");
        return mm_appendf(out, len, 0, "forgotten %s #%s", a, b);
    }
    if (!strcmp(cmd, "reset-habituation")) { br_reset_habituation(&m->br); return mm_appendf(out, len, 0, "habituation reset"); }
    if (!strcmp(cmd, "seed")) { m->br.rng = (uint32_t)strtoul(a, NULL, 10) | 1u; return mm_appendf(out, len, 0, "noise seed %s", a); }
    if (!strcmp(cmd, "reset-strategy")) { mind_default_strategy(m); return mm_appendf(out, len, 0, "strategy values reset to role defaults"); }
    return -mm_appendf(out, len, 0, "commands: set <param> <v> | curious on|off | forget assoc|fact|episode <n> | "
                                    "reset-habituation | reset-strategy | seed <n>");
}
