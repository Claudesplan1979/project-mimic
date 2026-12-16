/*
 * MM_MEMORY.C -- the memory systems.
 *
 *   SENSORY     ring of the last MM_SENSE_N raw inputs (Mimic.sense)
 *   SHORT-TERM  residual activation in the virtual brain (mm_brain.c)
 *   EPISODIC    Episode[]: individual observations with time and source
 *   ASSOCIATIVE Assoc[] (stimulus -> response) + Hebbian synapses
 *   PROCEDURAL  Gram[]: sequence statistics, orders 1..3, used to predict
 *               and to reproduce learned ways of speaking or writing
 *   SEMANTIC    Fact[]: subject / relation / object triples extracted from
 *               what was observed
 *   CONTEXTUAL  tick + source label stored with every episode, pair, fact
 *   (EXPERIMENTAL memory lives in Mimic.ex, written by the bench network)
 *
 * Memory is not a growing tape recording: consolidation merges duplicates,
 * decays and prunes weak connections, forgets punished behaviour and
 * re-derives categories (clusters) from the episodes.
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include "mm_internal.h"

#define MAX_EPISODES 50000

const char *mem_word(Mimic *m, int id)
{
    return (id >= 0 && id < m->br.nn) ? m->br.n[id].s : "?";
}

/* display form: proper nouns keep their capital, "i" becomes "I" */
void mem_display(Mimic *m, int id, char *buf)
{
    Neuron *n = &m->br.n[id];
    strcpy(buf, n->s);
    if (!strcmp(buf, "i") || mm_starts(buf, "i'")) buf[0] = 'I';
    else if (n->caps > 0 && n->caps * 2 >= n->mid) buf[0] = (char)toupper((unsigned char)buf[0]);
}

void mem_sense(Mimic *m, const char *raw)
{
    free(m->sense[m->sense_pos]);
    m->sense[m->sense_pos] = mm_strdup(raw);
    m->sense_pos = (m->sense_pos + 1) % MM_SENSE_N;
}

/* ---------------- procedural memory (sequence statistics) ---------------- */
static uint64_t gramkey(int order, const int *ctx)
{
    uint64_t k = (uint64_t)order * 0x9E3779B97F4A7C15ULL; int i;
    for (i = 0; i < order; i++) k = k * 1000003ULL + (uint64_t)(ctx[i] + 1);
    return k;
}

Gram *mem_gram(Mimic *m, int order, const int *ctx, int create)
{
    uint64_t k = gramkey(order, ctx);
    int g = hm_get(&m->grammap, k);
    if (g >= 0) return &m->gr[g];
    if (!create) return NULL;
    m->gr = mm_grow(m->gr, &m->capgr, m->ngr + 1, sizeof(Gram));
    memset(&m->gr[m->ngr], 0, sizeof(Gram));
    m->gr[m->ngr].order = order;
    memcpy(m->gr[m->ngr].ctx, ctx, sizeof(int) * (size_t)order);
    hm_put(&m->grammap, k, m->ngr);
    return &m->gr[m->ngr++];
}

void gram_add(Gram *g, int next, int c)
{
    int i;
    for (i = 0; i < g->n; i++) if (g->next[i] == next) { g->cnt[i] += c; g->total += c; return; }
    if (g->n >= g->cap) {
        g->cap = g->cap ? g->cap * 2 : 4;
        g->next = realloc(g->next, sizeof(int) * (size_t)g->cap);
        g->cnt = realloc(g->cnt, sizeof(int) * (size_t)g->cap);
    }
    g->next[g->n] = next; g->cnt[g->n] = c; g->n++; g->total += c;
}

static int gram_argmax(Gram *g)
{
    int i, b = -1, bc = 0;
    for (i = 0; i < g->n; i++) if (g->cnt[i] > bc) { bc = g->cnt[i]; b = g->next[i]; }
    return b;
}

/* predictive learning: guess the next token before seeing it */
static int predict(Mimic *m, const int *seq, int pos)
{
    int k;
    for (k = MM_ORDER; k >= 1; k--) {
        Gram *g;
        if (pos - k < 0) continue;
        g = mem_gram(m, k, seq + pos - k, 0);
        if (g && g->total) return gram_argmax(g);
    }
    return -1;
}

/* Tokenise an observation, create/update neurons, learn sequences.
 * Returns the content-word neuron ids (deduplicated) in ids_out. */
int mem_observe_tokens(Mimic *m, const char *text, int learn_seq, int *ids_out, int maxids)
{
    static char toks[MM_MAXTOK][48];
    static int caps[MM_MAXTOK], seq[MM_MAXTOK + 64];
    int nt = mm_tokenize(text, toks, caps, MM_MAXTOK), i, ns = 0, nid = 0, start = 1;
    for (i = 0; i < nt && ns < MM_MAXTOK + 60; i++) {
        int id = br_word(&m->br, toks[i], 1), j, dup = 0;
        if (start) { seq[ns++] = i == 0 ? MM_PAR : MM_BOS; }
        m->br.n[id].count++;
        if (!start) { m->br.n[id].mid++; if (caps[i]) m->br.n[id].caps++; }
        seq[ns++] = id;
        start = (toks[i][0] == '.' || toks[i][0] == '!' || toks[i][0] == '?');
        if (mm_is_word(toks[i]) && !mm_is_stop(toks[i]) && nid < maxids) {
            for (j = 0; j < nid; j++) if (ids_out[j] == id) dup = 1;
            if (!dup) ids_out[nid++] = id;
        }
    }
    if (learn_seq) {
        for (i = 1; i < ns; i++) {
            int k, p;
            if (seq[i] == MM_BOS || seq[i] == MM_PAR) continue;
            p = predict(m, seq, i);
            if (p >= 0) {
                int hit = (p == seq[i]);
                m->pred_total++; m->pred_hit += hit;
                m->pred_ema = m->pred_ema * 0.995 + 0.005 * hit;
            }
            for (k = 1; k <= MM_ORDER; k++) {
                int b, ok = 1;
                if (i - k < 0) break;
                for (b = i - k + 1; b < i; b++) if (seq[b] == MM_BOS || seq[b] == MM_PAR) ok = 0;  /* no context across sentences */
                if (!ok) break;
                gram_add(mem_gram(m, k, seq + i - k, 1), seq[i], 1);
            }
        }
    }
    return nid;
}

/* ---------------- document frequency ---------------- */
static void count_doc(Mimic *m, const SVec *v)
{
    int i;
    for (i = 0; i < v->n; i++) if (!(v->f[i].key & 0x80000000u)) {
        int df = hm_get(&m->stemdf, v->f[i].key);
        hm_put(&m->stemdf, v->f[i].key, df < 0 ? 1 : df + 1);
    }
    m->ndocs++;
}

/* query vector with spreading activation: strongly associated concepts
 * join the query at reduced weight, which lets recall generalise past
 * the exact words that were originally observed */
void mem_query_vec(Mimic *m, const char *text, SVec *out)
{
    static char toks[MM_MAXTOK][48];
    int nt, i, j;
    sv_from_text(m, text, out);
    if (m->p.spread_gain <= 0) return;
    nt = mm_tokenize(text, toks, NULL, MM_MAXTOK);
    for (i = 0; i < nt && i < 64; i++) {
        int id, nb[5], n; float w[5];
        if (!mm_is_word(toks[i]) || mm_is_stop(toks[i])) continue;
        id = br_word(&m->br, toks[i], 0);
        if (id < 0) continue;
        n = br_neighbors(&m->br, id, nb, w, 5);
        for (j = 0; j < n; j++) {
            SVec t; Feat f;
            if (w[j] < 0.3f || mm_is_stop(m->br.n[nb[j]].s)) continue;
            f.key = mm_stemkey(m->br.n[nb[j]].s);
            f.w = (float)(m->p.spread_gain * w[j]);
            t.f = &f; t.n = 1;
            sv_add_scaled(out, &t, 1.0f, 512);
        }
    }
}

/* ---------------- associative memory ---------------- */
int mem_add_assoc(Mimic *m, const char *stim, const char *resp, const char *src, float strength)
{
    SVec v; int i;
    sv_from_text(m, stim, &v);
    for (i = 0; i < m->nas; i++)
        if (!strcasecmp(m->as[i].resp, resp) && sv_cosine(m, &v, &m->as[i].v) > 0.97) {
            m->as[i].strength += 0.25f * strength;
            if (m->as[i].strength > 3) m->as[i].strength = 3;
            m->as[i].tick = m->tick;
            sv_free(&v);
            return i;
        }
    count_doc(m, &v);
    m->as = mm_grow(m->as, &m->capas, m->nas + 1, sizeof(Assoc));
    m->as[m->nas].stim = mm_strdup(stim);
    m->as[m->nas].resp = mm_strdup(resp);
    m->as[m->nas].v = v;
    m->as[m->nas].strength = strength;
    m->as[m->nas].uses = 0; m->as[m->nas].box = 0;
    m->as[m->nas].tick = m->tick;
    snprintf(m->as[m->nas].src, sizeof m->as[0].src, "%s", src ? src : "observed");
    return m->nas++;
}

int mem_best_assoc(Mimic *m, const char *query, double *sim, int exclude)
{
    SVec q; int i, best = -1; double bs = 0, braw = 0;
    mem_query_vec(m, query, &q);
    for (i = 0; i < m->nas; i++) {
        double s, f, st = m->as[i].strength;
        if (i == exclude || st <= -1.0) continue;
        s = sv_cosine(m, &q, &m->as[i].v);
        f = st > 0 ? 0.8 + 0.1 * (st > 2 ? 2 : st) : 0.3 + 0.5 * (1 + st);
        f += 0.002 * mm_frand(&m->br.rng);          /* analog noise breaks ties */
        if (s * f > bs) { bs = s * f; best = i; braw = s; }
    }
    sv_free(&q);
    *sim = braw;
    return best;
}

/* ---------------- episodic memory + unsupervised categories ---------------- */
void mem_cluster_episode(Mimic *m, int e)
{
    int c, best = -1; double bs = 0;
    for (c = 0; c < m->ncl; c++) {
        double s = sv_cosine_m(m, &m->ep[e].v, &m->cl[c].c, 1);
        if (s > bs) { bs = s; best = c; }
    }
    if (best >= 0 && bs >= m->p.cluster_threshold) {
        sv_add_scaled(&m->cl[best].c, &m->ep[e].v, 1.0f, 48);
        m->cl[best].n++;
        m->ep[e].cluster = best;
        return;
    }
    m->cl = mm_grow(m->cl, &m->capcl, m->ncl + 1, sizeof(Cluster));
    m->cl[m->ncl].c = sv_copy(&m->ep[e].v);
    m->cl[m->ncl].n = 1;
    m->cl[m->ncl].label[0] = 0;
    m->ep[e].cluster = m->ncl++;
}

int mem_add_episode(Mimic *m, const char *text, const char *src)
{
    Episode *e;
    if (m->nep >= MAX_EPISODES) return -1;
    m->ep = mm_grow(m->ep, &m->capep, m->nep + 1, sizeof(Episode));
    e = &m->ep[m->nep];
    e->text = mm_strdup(text);
    sv_from_text(m, text, &e->v);
    if (!e->v.n) { free(e->text); sv_free(&e->v); return -1; }
    count_doc(m, &e->v);
    e->tick = m->tick;
    snprintf(e->src, sizeof e->src, "%s", src ? src : "observed");
    m->nep++;
    mem_cluster_episode(m, m->nep - 1);
    return m->nep - 1;
}

int mem_find_episodes(Mimic *m, const char *query, int *idx, double *sims, int max)
{
    SVec q; int i, n = 0, j;
    mem_query_vec(m, query, &q);
    for (i = 0; i < m->nep; i++) {
        double s = sv_cosine(m, &q, &m->ep[i].v);
        if (s <= 0.05) continue;
        if (n < max) { idx[n] = i; sims[n] = s; n++; }
        else if (s > sims[n - 1]) { idx[n - 1] = i; sims[n - 1] = s; }
        else continue;
        for (j = n - 1; j > 0 && sims[j] > sims[j - 1]; j--) {
            double ts = sims[j]; int ti = idx[j];
            sims[j] = sims[j - 1]; idx[j] = idx[j - 1]; sims[j - 1] = ts; idx[j - 1] = ti;
        }
    }
    sv_free(&q);
    return n;
}

/* name a category after the words that weigh most in its centroid */
void mem_cluster_label(Mimic *m, int c, char *buf, int len)
{
    static char toks[MM_MAXTOK][48];
    char best[3][48] = {{0}}; double bw[3] = {0, 0, 0};
    int e, i, k, seen = 0;
    for (e = 0; e < m->nep && seen < 40; e++) {
        int nt;
        if (m->ep[e].cluster != c) continue;
        seen++;
        nt = mm_tokenize(m->ep[e].text, toks, NULL, 256);
        for (i = 0; i < nt; i++) {
            uint32_t key; double w = 0; int f, dup = 0;
            if (!mm_is_word(toks[i]) || mm_is_stop(toks[i]) || strlen(toks[i]) < 3) continue;
            key = mm_stemkey(toks[i]);
            for (f = 0; f < m->cl[c].c.n; f++) if (m->cl[c].c.f[f].key == key) { w = m->cl[c].c.f[f].w * mm_idf(m, key); break; }
            for (k = 0; k < 3; k++) if (!strcmp(best[k], toks[i])) dup = 1;
            if (dup || w <= 0) continue;
            for (k = 0; k < 3; k++) if (w > bw[k]) {
                int z;
                for (z = 2; z > k; z--) { bw[z] = bw[z - 1]; strcpy(best[z], best[z - 1]); }
                bw[k] = w; strcpy(best[k], toks[i]);
                break;
            }
        }
    }
    snprintf(buf, (size_t)len, "%s%s%s%s%s", best[0], best[1][0] ? "/" : "", best[1],
             best[2][0] ? "/" : "", best[2]);
    if (!buf[0]) snprintf(buf, (size_t)len, "(unnamed)");
}

void mem_recluster(Mimic *m)
{
    int c, e, pass;
    for (c = 0; c < m->ncl; c++) sv_free(&m->cl[c].c);
    m->ncl = 0;
    for (e = 0; e < m->nep; e++) mem_cluster_episode(m, e);
    for (pass = 0; pass < 2 && m->ncl > 1; pass++) {      /* k-means refinement */
        int *remap = malloc(sizeof(int) * (size_t)m->ncl), nc = 0;
        for (e = 0; e < m->nep; e++) {
            int best = m->ep[e].cluster; double bs = -1;
            for (c = 0; c < m->ncl; c++) {
                double s = sv_cosine_m(m, &m->ep[e].v, &m->cl[c].c, 1);
                if (s > bs) { bs = s; best = c; }
            }
            m->ep[e].cluster = best;
        }
        for (c = 0; c < m->ncl; c++) { sv_free(&m->cl[c].c); m->cl[c].n = 0; }
        for (e = 0; e < m->nep; e++) {
            Cluster *k = &m->cl[m->ep[e].cluster];
            sv_add_scaled(&k->c, &m->ep[e].v, 1.0f, 48); k->n++;
        }
        for (c = 0; c < m->ncl; c++) {
            if (m->cl[c].n) { remap[c] = nc; if (nc != c) m->cl[nc] = m->cl[c]; nc++; }
            else { remap[c] = -1; sv_free(&m->cl[c].c); }
        }
        for (e = 0; e < m->nep; e++) m->ep[e].cluster = remap[m->ep[e].cluster];
        m->ncl = nc;
        free(remap);
    }
}

/* ---------------- semantic memory ---------------- */
void mem_subject_norm(const char *in, char *out, int len)
{
    static const char *DET[] = { "the ", "a ", "an ", NULL };
    char buf[256]; int i, again = 1;
    snprintf(buf, sizeof buf, "%s", in);
    mm_lower(buf); mm_trim(buf);
    while (again) {
        again = 0;
        for (i = 0; DET[i]; i++) if (mm_starts(buf, DET[i])) {
            memmove(buf, buf + strlen(DET[i]), strlen(buf) - strlen(DET[i]) + 1);
            again = 1;
        }
    }
    { size_t n = strlen(buf); while (n && strchr(".?!,;: ", buf[n - 1])) buf[--n] = 0; }
    snprintf(out, (size_t)len, "%s", buf);
}

int mem_add_fact(Mimic *m, const char *s, const char *r, const char *o, float conf)
{
    int i; char sn[128], on[256];
    mem_subject_norm(s, sn, sizeof sn);
    snprintf(on, sizeof on, "%s", o); mm_lower(on); mm_trim(on);
    { size_t n = strlen(on); while (n && strchr(".?!,;: ", on[n - 1])) on[--n] = 0; }
    if (!sn[0] || !on[0]) return -1;
    for (i = 0; i < m->nfa; i++)
        if (!strcmp(m->fa[i].subj, sn) && !strcmp(m->fa[i].rel, r) && !strcmp(m->fa[i].obj, on)) {
            m->fa[i].count++;
            m->fa[i].conf += (1.0f - m->fa[i].conf) * 0.3f;
            m->fa[i].tick = m->tick;
            return i;
        }
    m->fa = mm_grow(m->fa, &m->capfa, m->nfa + 1, sizeof(Fact));
    m->fa[m->nfa].subj = mm_strdup(sn);
    m->fa[m->nfa].rel = mm_strdup(r);
    m->fa[m->nfa].obj = mm_strdup(on);
    m->fa[m->nfa].conf = conf; m->fa[m->nfa].count = 1; m->fa[m->nfa].box = 0;
    m->fa[m->nfa].tick = m->tick;
    m->fa[m->nfa].surf[0] = 0; m->fa[m->nfa].the = 0;
    return m->nfa++;
}

static const struct { const char *verb, *rel; int takes_prep; } VERBS[] = {
    {"is","is",0},{"are","is",0},{"was","is",0},{"were","is",0},{"'s","is",0},
    {"has","has",0},{"have","has",0},{"had","has",0},
    {"likes","likes",0},{"like","likes",0},{"loves","loves",0},{"love","loves",0},
    {"hates","hates",0},{"hate","hates",0},{"eats","eats",0},{"eat","eats",0},
    {"lives","lives in",1},{"live","lives in",1},{"lived","lives in",1},
    {"works","works",1},{"work","works",1},{"wants","wants",0},{"want","wants",0},
    {"can","can",0},{"needs","needs",0},{"need","needs",0},{"means","means",0},
    {"contains","contains",0},{"makes","makes",0},{"causes","causes",0},
    {"enjoys","likes",0},{"enjoy","likes",0},{"became","is",0},
    {"liked","likes",0},{"loved","loves",0},{"hated","hates",0},{"wanted","wants",0},
    {"needed","needs",0},{"ate","eats",0},
    {NULL,NULL,0} };

static int bad_subject(const char *w)
{
    static const char *B[] = {"he","she","it","they","this","that","there","what","who","how",
        "which","where","when","why","you","we","these","those","here","everyone","nobody",
        "someone","something","nothing","everything","one","all", NULL};
    int i; for (i = 0; B[i]; i++) if (!strcmp(B[i], w)) return 1;
    return 0;
}

/* Extract subject-relation-object triples from declarative sentences.
 * `speaker` (may be NULL) is who "I"/"my" refers to. */
void mem_extract_facts(Mimic *m, const char *text, const char *speaker)
{
    static char toks[MM_MAXTOK][48];
    int nt = mm_tokenize(text, toks, NULL, MM_MAXTOK), s = 0;
    char spk[64];
    snprintf(spk, sizeof spk, "%s", speaker ? speaker : "");
    mm_lower(spk);
    while (s < nt) {
        int e = s, n, i, v = -1, vi = -1;
        char subj[128] = "", obj[256] = "", rel[64] = "";
        while (e < nt && !strchr(".!?;", toks[e][0])) e++;
        n = e - s;
        if (e < nt && toks[e][0] == '?') { s = e + 1; continue; }   /* questions carry no facts */
        if (n >= 3) {
            char (*w)[48] = toks + s;
            int first = 0;
            if (!strcmp(w[0], "and") || !strcmp(w[0], "but") || !strcmp(w[0], "so")) first = 1;
            if (n - first >= 4 && !strcmp(w[first], "my") && !strcmp(w[first+1], "name") && !strcmp(w[first+2], "is") && spk[0]) {
                strcpy(subj, spk); strcpy(rel, "name"); v = first + 2;
            } else if (n - first >= 5 && !strcmp(w[first], "my") &&
                       (!strcmp(w[first+1], "favorite") || !strcmp(w[first+1], "favourite")) && spk[0]) {
                for (i = first + 3; i < n && i < first + 6; i++) if (!strcmp(w[i], "is") || !strcmp(w[i], "are")) break;
                if (i < n - 1 && i < first + 6) {
                    int k; strcpy(subj, spk); strcpy(rel, "favorite");
                    for (k = first + 2; k < i; k++) { strcat(rel, " "); strncat(rel, w[k], 20); }
                    v = i;
                }
            } else {
                for (i = first + 1; i < n && i <= first + 4; i++) {
                    int k;
                    for (k = 0; VERBS[k].verb; k++) if (!strcmp(w[i], VERBS[k].verb)) break;
                    if (VERBS[k].verb) { v = i; vi = k; break; }
                    if (!mm_is_word(w[i])) break;
                }
                if (v > first) {
                    int k;
                    if (v - first == 1 && (!strcmp(w[first], "i") || !strcmp(w[first], "i'm"))) {
                        if (!spk[0]) { s = e + 1; continue; }
                        strcpy(subj, spk);
                    } else if (!strcmp(w[first], "my") && spk[0] && v - first >= 2) {
                        snprintf(subj, sizeof subj, "%s's", spk);       /* "my laptop" -> "<speaker>'s laptop" */
                        for (k = first + 1; k < v; k++) { strcat(subj, " "); strncat(subj, w[k], 40); }
                    } else if (bad_subject(w[first]) || !strcmp(w[first], "my") || !strcmp(w[first], "your")) { s = e + 1; continue; }
                    else for (k = first; k < v; k++) {
                        if (!mm_is_word(w[k])) { subj[0] = 0; break; }
                        if (subj[0]) strcat(subj, " ");
                        strncat(subj, w[k], 40);
                    }
                    strcpy(rel, VERBS[vi].rel);
                    if (!strcmp(w[v], "can") && v + 1 < n) { /* "birds can fly" */ }
                    if (VERBS[vi].takes_prep && v + 1 < n &&
                        (!strcmp(w[v+1], "in") || !strcmp(w[v+1], "at") || !strcmp(w[v+1], "on") || !strcmp(w[v+1], "as")))
                        { if (strcmp(rel, "lives in")) { strcat(rel, " "); strcat(rel, w[v+1]); } v++; }
                    if (!strcmp(rel, "is") && v + 1 < n && !strcmp(w[v+1], "not")) { subj[0] = 0; }
                }
            }
            if (subj[0] && v > 0 && v + 1 < n) {
                int k, cnt = 0;
                for (k = v + 1; k < n && cnt < 14; k++) {
                    if (w[k][0] == ',' && k + 1 < n && mm_is_word(w[k + 1])) { strcat(obj, ","); continue; }
                    if (!mm_is_word(w[k])) break;
                    if (obj[0]) strcat(obj, " ");
                    strncat(obj, w[k], 40); cnt++;
                }
                if (obj[0] && strlen(subj) < 60) {
                    int fi = mem_add_fact(m, subj, rel, obj, 0.5f), vv = v;
                    if (fi >= 0) {
                        while (vv > 0 && !(mm_is_word(w[vv]) && (!strcmp(w[vv], "are") || !strcmp(w[vv], "were") ||
                               !strcmp(w[vv], "have") || !strcmp(w[vv], "is") || !strcmp(w[vv], "was") || !strcmp(w[vv], "has")))) vv--;
                        if (vv > 0) snprintf(m->fa[fi].surf, sizeof m->fa[fi].surf, "%s", w[vv]);
                        m->fa[fi].the = !strcmp(w[first], "the");
                    }
                }
            }
        }
        s = e + 1;
    }
}

int mem_facts_about(Mimic *m, const char *subj, const char *rel, int *idx, int max)
{
    char sn[128]; int i, n = 0, j;
    mem_subject_norm(subj, sn, sizeof sn);
    if (!sn[0]) return 0;
    for (i = 0; i < m->nfa; i++) {
        Fact *f = &m->fa[i];
        size_t ls = strlen(f->subj), lq = strlen(sn);
        int match = !strcmp(f->subj, sn) ||
                    (ls > lq && !strcmp(f->subj + ls - lq, sn) && f->subj[ls - lq - 1] == ' ');
        if (!match && lq > 3 && ls > 3) {      /* singular/plural */
            char a[48], b[48];
            if (ls < 48 && lq < 48) { mm_stem(f->subj, a); mm_stem(sn, b); match = !strcmp(a, b); }
        }
        if (!match) continue;
        if (rel && strcmp(f->rel, rel) && !(mm_starts(rel, "favorite") && mm_starts(f->rel, rel))) continue;
        if (n < max) idx[n++] = i;
        for (j = n - 1; j > 0; j--) {
            Fact *x = &m->fa[idx[j]], *y = &m->fa[idx[j - 1]];
            if (x->conf * x->count > y->conf * y->count) { int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t; }
        }
    }
    return n;
}

/* ---------------- generation (reproducing learned sequences) ---------------- */
static int sample_next(Mimic *m, const int *ctx, int nctx, const int *topic, int ntopic,
                       const int *recent, int nrecent)
{
    int k;
    for (k = nctx < MM_ORDER ? nctx : MM_ORDER; k >= 1; k--) {
        Gram *g = mem_gram(m, k, ctx + nctx - k, 0);
        double tot = 0, r, wsum[256]; int i, n;
        if (!g || !g->total) continue;
        if (k > 1 && g->n == 1 && mm_frand(&m->br.rng) < 0.25) {   /* creative back-off */
            Gram *lo = mem_gram(m, k - 1, ctx + nctx - k + 1, 0);
            if (lo && lo->n > 2) continue;
        }
        n = g->n < 256 ? g->n : 256;
        for (i = 0; i < n; i++) {
            int id = g->next[i], j;
            double w = pow((double)g->cnt[i], 1.0 / (m->p.temperature > 0.05 ? m->p.temperature : 0.05));
            if (id == MM_BOS || id == MM_PAR) w = 0;
            else {
                w *= 1.0 + m->p.prime_gain * m->br.n[id].out;
                for (j = 0; j < ntopic; j++) if (topic[j] == id) w *= 3.0;
                for (j = 0; j < nrecent; j++) if (recent[j] == id && mm_is_word(m->br.n[id].s)) w *= 0.3;
            }
            tot += w; wsum[i] = tot;
        }
        if (tot <= 0) continue;
        r = mm_frand(&m->br.rng) * tot;
        for (i = 0; i < n; i++) if (r <= wsum[i]) return g->next[i];
        return g->next[n - 1];
    }
    return -1;
}

/* draft one sentence from a start context; returns token count (ctx[0] is the start marker) */
static int draft_sentence(Mimic *m, int start, int *ctx, const int *tids, int nt, int maxwords)
{
    int nc = 1, words = 0;
    ctx[0] = start;
    while (nc < 120) {
        int nx = sample_next(m, ctx, nc, tids, nt, ctx + (nc > 6 ? nc - 6 : 0), nc > 6 ? 6 : nc);
        if (nx < 0) break;
        ctx[nc++] = nx;
        if (mm_is_word(m->br.n[nx].s)) words++;
        if (strchr(".!?", m->br.n[nx].s[0])) break;
        if (words >= maxwords) break;
    }
    return nc;
}

/* Generate-and-test: draft several candidate sentences, score them against
 * the topic, short-term memory and the previous sentence, keep the best.
 * This is the observe -> reproduce -> compare loop applied to language. */
int mem_generate(Mimic *m, const char *topic, int sentences, int maxwords, char *out, int len)
{
    int tids[32], nt = 0, sidx, pos = 0, produced = 0, prev[128], nprev = 0;
    uint64_t used[64]; int nused = 0;
    out[0] = 0;
    if (topic && *topic) {
        nt = mem_observe_tokens(m, topic, 0, tids, 32);
        { int i; for (i = 0; i < nt; i++) m->br.n[tids[i]].count--; }  /* priming is not exposure */
        br_stimulate(m, tids, nt, 1.0, 6);
    }
    for (sidx = 0; sidx < sentences; sidx++) {
        int best[128], nbest = 0, cand[128], d, i, words = 0;
        double bs = -1e9;
        int ontopic = 0;
        /* the opening sentence keeps drafting (up to 80) until one is on topic */
        for (d = 0; d < (sidx == 0 ? 20 : 10) || (sidx == 0 && nt && !ontopic && d < 80); d++) {
            int nc = draft_sentence(m, sidx == 0 ? MM_PAR : MM_BOS, cand, tids, nt, maxwords), w = 0, ok, z;
            double sc = 0, prim = 0; int ncw = 0; uint64_t h = 1469598103934665603ULL;
            if (nc <= 1) continue;
            for (i = 1; i < nc; i++) {
                const char *s = m->br.n[cand[i]].s;
                h = (h ^ (uint64_t)cand[i]) * 1099511628211ULL;
                if (!mm_is_word(s)) continue;
                w++;
                if (mm_is_stop(s)) continue;
                for (z = 1; z < i; z++) if (cand[z] == cand[i]) { sc -= 0.8; break; }   /* looping        */
                for (z = 0; z < nt; z++) if (tids[z] == cand[i]) { sc += 3.0; ontopic = 1; }  /* on topic */
                for (z = 0; z < nprev; z++) if (prev[z] == cand[i]) { sc += 0.7; break; } /* follows on     */
                prim += m->br.n[cand[i]].out; ncw++;                                /* primed concept */
            }
            if (ncw) sc += prim / ncw;            /* mean, so long sentences gain no advantage */
            ok = strchr(".!?", m->br.n[cand[nc - 1]].s[0]) != NULL;
            if (w < 3) sc -= 5;
            if (!ok) sc -= 1;
            for (z = 0; z < nused; z++) if (used[z] == h) sc -= 10;                 /* no repeats     */
            sc += 0.3 * mm_frand(&m->br.rng);
            if (sc > bs) { bs = sc; nbest = nc; memcpy(best, cand, sizeof(int) * (size_t)nc); }
        }
        if (!nbest) return produced ? pos : 0;          /* nothing learned yet */
        {
            char sent[2048]; int sp = 0; uint64_t h = 1469598103934665603ULL;
            sent[0] = 0;
            for (i = 1; i < nbest; i++) {
                char w[64]; const char *s = m->br.n[best[i]].s;
                h = (h ^ (uint64_t)best[i]) * 1099511628211ULL;
                mem_display(m, best[i], w);
                if (i == 1) w[0] = (char)toupper((unsigned char)w[0]);
                if (mm_is_word(s) && sp) sp = mm_appendf(sent, sizeof sent, sp, " ");
                sp = mm_appendf(sent, sizeof sent, sp, "%s", w);
                if (mm_is_word(s)) words++;
            }
            if (!strchr(".!?", m->br.n[best[nbest - 1]].s[0])) sp = mm_appendf(sent, sizeof sent, sp, ".");
            if (nused < 64) used[nused++] = h;
            pos = mm_appendf(out, len, pos, "%s%s", produced ? " " : "", sent);
            produced++;
        }
        /* the characters of the opening sentence stay in focus; each sentence
         * re-primes short-term memory so the next tends to follow on */
        nprev = 0;
        for (i = 1; i < nbest && nprev < 128; i++)
            if (mm_is_word(m->br.n[best[i]].s) && !mm_is_stop(m->br.n[best[i]].s) && strlen(m->br.n[best[i]].s) > 2)
                prev[nprev++] = best[i];
        if (produced == 1 || !nt)
            for (i = 0; i < nprev && nt < 6; i++) {
                int q, dup = 0;
                for (q = 0; q < nt; q++) if (tids[q] == prev[i]) dup = 1;
                if (!dup && m->br.n[prev[i]].count < 40) tids[nt++] = prev[i];
            }
        br_stimulate(m, prev, nprev, 0.6, 4);
        (void)words;
    }
    return pos;
}

/* ---------------- consolidation ("sleep") ---------------- */
static void del_assoc(Mimic *m, int i)
{
    free(m->as[i].stim); free(m->as[i].resp); sv_free(&m->as[i].v);
    memmove(&m->as[i], &m->as[i + 1], sizeof(Assoc) * (size_t)(m->nas - i - 1));
    m->nas--;
    if (m->last_assoc == i) m->last_assoc = -1; else if (m->last_assoc > i) m->last_assoc--;
}
static void del_episode(Mimic *m, int i)
{
    free(m->ep[i].text); sv_free(&m->ep[i].v);
    memmove(&m->ep[i], &m->ep[i + 1], sizeof(Episode) * (size_t)(m->nep - i - 1));
    m->nep--;
}
static void del_fact(Mimic *m, int i)
{
    free(m->fa[i].subj); free(m->fa[i].rel); free(m->fa[i].obj);
    memmove(&m->fa[i], &m->fa[i + 1], sizeof(Fact) * (size_t)(m->nfa - i - 1));
    m->nfa--;
}
int mem_forget(Mimic *m, const char *what, int i)
{
    if (!strcmp(what, "assoc") && i >= 0 && i < m->nas) { del_assoc(m, i); return 0; }
    if (!strcmp(what, "episode") && i >= 0 && i < m->nep) { del_episode(m, i); mem_recluster(m); return 0; }
    if (!strcmp(what, "fact") && i >= 0 && i < m->nfa) { del_fact(m, i); return 0; }
    return -1;
}

int mem_consolidate(Mimic *m, char *out, int len)
{
    int pruned = 0, merged = 0, forgot = 0, dupep = 0, i, j, pos = 0, ns0 = m->br.ns, cl0 = m->ncl;
    br_decay(m, &pruned);
    if (m->nas <= 4000)
        for (i = 0; i < m->nas; i++)
            for (j = m->nas - 1; j > i; j--)
                if (!strcasecmp(m->as[i].resp, m->as[j].resp) && sv_cosine(m, &m->as[i].v, &m->as[j].v) > 0.95) {
                    float a = m->as[i].strength, b = m->as[j].strength;
                    m->as[i].strength = (a > b ? a : b) + 0.1f * (a < b ? a : b);
                    if (m->as[i].strength > 3) m->as[i].strength = 3;
                    m->as[i].uses += m->as[j].uses;
                    del_assoc(m, j); merged++;
                }
    for (i = m->nas - 1; i >= 0; i--)
        if (m->as[i].strength <= -0.8f) { del_assoc(m, i); forgot++; }
    {
        HMap seen; hm_init(&seen);
        for (i = 0; i < m->nep; i++) {
            uint64_t h = mm_hash(m->ep[i].text);
            if (hm_get(&seen, h) >= 0) { del_episode(m, i); i--; dupep++; }
            else hm_put(&seen, h, i);
        }
        hm_free(&seen);
    }
    for (i = m->nfa - 1; i >= 0; i--)          /* weak, unconfirmed, old facts fade */
        if (m->fa[i].conf < 0.2f && m->fa[i].count <= 1 && m->tick - m->fa[i].tick > 500) { del_fact(m, i); forgot++; }
    mem_recluster(m);
    br_reset_habituation(&m->br);
    pos = mm_appendf(out, len, pos,
        "CONSOLIDATION COMPLETE\n"
        "  synapses decayed by %.0f%%, pruned %d of %d (now %d)\n"
        "  duplicate behaviours merged: %d   punished/faded items forgotten: %d\n"
        "  duplicate episodes removed: %d   categories rebuilt: %d -> %d\n"
        "  habituation reset (rested)\n",
        m->p.syn_decay * 100, pruned, ns0, m->br.ns, merged, forgot, dupep, cl0, m->ncl);
    return pos;
}

void mem_free_all(Mimic *m)
{
    int i;
    for (i = 0; i < m->nas; i++) { free(m->as[i].stim); free(m->as[i].resp); sv_free(&m->as[i].v); }
    for (i = 0; i < m->nep; i++) { free(m->ep[i].text); sv_free(&m->ep[i].v); }
    for (i = 0; i < m->nfa; i++) { free(m->fa[i].subj); free(m->fa[i].rel); free(m->fa[i].obj); }
    for (i = 0; i < m->ncl; i++) sv_free(&m->cl[i].c);
    for (i = 0; i < m->ngr; i++) { free(m->gr[i].next); free(m->gr[i].cnt); }
    for (i = 0; i < m->nex; i++) { free(m->ex[i].kind); free(m->ex[i].summary); }
    for (i = 0; i < MM_SENSE_N; i++) free(m->sense[i]);
    free(m->as); free(m->ep); free(m->fa); free(m->cl); free(m->gr); free(m->ex);
    hm_free(&m->grammap); hm_free(&m->stemdf);
    free(m->last_in); free(m->last_out); free(m->teach_stim);
    br_free(&m->br);
}
