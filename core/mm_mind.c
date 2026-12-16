/*
 * MM_MIND.C -- the decision engine and the public observation/interaction API.
 *
 * Every turn the mind:
 *   1. senses the input (sensory buffer) and stimulates the virtual brain
 *      (novelty, short-term priming)
 *   2. checks the protected safety layer (honest identity)
 *   3. finishes any pending exchange (a lesson it asked for, a quiz answer)
 *   4. gathers candidate responses from competing strategies:
 *        ASSOC     learned stimulus->response behaviour
 *        FACT      semantic memory (facts extracted from observation)
 *        GENERATE  procedural memory: reproduce a learned way of speaking
 *        RECALL    episodic memory: the closest thing it has observed
 *   5. weighs them by confidence x learned value of that strategy for its
 *      current role. Reinforcement (mimic_feedback) changes those values,
 *      so each trained "program" develops its own habits.
 *   6. if nothing is good enough, it asks to be taught (curiosity).
 *
 * The handful of fixed phrases it understands ("quiz me", "tell me a story",
 * "find ...", "remember that ...") are documented "innate reflexes": wiring
 * that lets a person drive the learning, not learned behaviour. They are
 * listed in docs/ARCHITECTURE.md so nobody mistakes them for learning.
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include "mm_internal.h"

const char *STRAT_NAME[S_N] = { "assoc", "fact", "generate", "recall" };
static const char *ROLE_NAME[R_N] = { "storyteller", "teacher", "helper", "organizer", "persona", "custom" };

const char *mind_role_name(int r) { return (r >= 0 && r < R_N) ? ROLE_NAME[r] : "?"; }
int mind_role_from(const char *s)
{
    int i; for (i = 0; i < R_N; i++) if (!strcasecmp(s, ROLE_NAME[i])) return i;
    return -1;
}

void mind_default_params(Params *p)
{
    p->eta_hebb = 0.15; p->syn_decay = 0.05; p->hab_rate = 0.08; p->hab_recover = 0.02;
    p->noise = 0.02; p->temperature = 0.8; p->assoc_threshold = 0.42; p->spread_gain = 0.25;
    p->cluster_threshold = 0.20; p->prime_gain = 2.0; p->learn_from_chat = 1; p->curious = 1;
}

void mind_default_strategy(Mimic *m)
{
    static const double PRIOR[R_N][S_N] = {
        /* assoc fact  gen  recall */
        { 0.8, 0.7, 1.0, 0.5 },   /* storyteller */
        { 0.9, 1.0, 0.3, 0.7 },   /* teacher     */
        { 1.0, 0.9, 0.3, 0.6 },   /* helper      */
        { 0.6, 0.8, 0.2, 1.0 },   /* organizer   */
        { 1.0, 0.9, 0.6, 0.4 },   /* persona     */
        { 0.9, 0.9, 0.5, 0.6 } }; /* custom      */
    memcpy(m->strat, PRIOR, sizeof PRIOR);
}

/* ================= public lifetime + role ================= */
Mimic *mimic_create(const char *identity)
{
    Mimic *m = calloc(1, sizeof *m);
    snprintf(m->identity, sizeof m->identity, "%s", identity && *identity ? identity : "MIMIC");
    m->role = R_HELPER;
    mind_default_params(&m->p);
    mind_default_strategy(m);
    m->safe.honest_identity = 1;
    br_init(&m->br);
    hm_init(&m->stemdf); hm_init(&m->grammap);
    m->last_assoc = -1; m->last_strategy = -1; m->quiz_item = -1;
    return m;
}

void mimic_destroy(Mimic *m) { if (m) { mem_free_all(m); free(m); } }
const char *mimic_version(void) { return MM_VERSION; }

int mimic_set_role(Mimic *m, const char *role)
{
    int r = mind_role_from(role);
    if (r < 0) return -1;
    m->role = r;
    return 0;
}
int mimic_set_identity(Mimic *m, const char *name)
{
    if (!name || !*name) return -1;
    snprintf(m->identity, sizeof m->identity, "%s", name);
    mm_trim(m->identity);
    return 0;
}
int mimic_set_consent(Mimic *m, const char *st)
{
    snprintf(m->safe.consent, sizeof m->safe.consent, "%s", st ? st : "");
    mm_trim(m->safe.consent);
    return 0;
}

/* ================= observation ================= */
int mind_observe(Mimic *m, const char *text, const char *speaker, int as_episode)
{
    int ids[256], n;
    m->tick++; m->observations++;
    mem_sense(m, text);
    n = mem_observe_tokens(m, text, 1, ids, 256);
    br_hebb(m, ids, n);
    br_stimulate(m, ids, n, 1.0, 4);
    mem_extract_facts(m, text, speaker);
    if (as_episode) mem_add_episode(m, text, speaker ? speaker : "observed");
    return n;
}

int mind_pair(Mimic *m, const char *stim, const char *resp, const char *src, const char *speaker)
{
    int ids[512], n, n2;
    m->tick++; m->observations++;
    mem_add_assoc(m, stim, resp, src, 1.0f);
    n = mem_observe_tokens(m, stim, 0, ids, 256);          /* hearing the stimulus */
    n2 = mem_observe_tokens(m, resp, 1, ids + n, 256);     /* the behaviour to reproduce */
    br_hebb(m, ids, n + n2);                               /* question words <-> answer words */
    br_stimulate(m, ids, n + n2, 1.0, 4);
    mem_extract_facts(m, resp, speaker);
    return n + n2;
}

int mimic_observe_text(Mimic *m, const char *text, const char *speaker)
{ return mind_observe(m, text, speaker, 1); }
int mimic_observe_pair(Mimic *m, const char *s, const char *r, const char *src)
{ return mind_pair(m, s, r, src ? src : "observed", NULL); }

int mimic_observe_record(Mimic *m, const char *rec)
{
    int ids[256], n;
    m->tick++; m->observations++;
    n = mem_observe_tokens(m, rec, 0, ids, 256);
    br_hebb(m, ids, n);
    mem_extract_facts(m, rec, NULL);
    return mem_add_episode(m, rec, "record");
}

/* ================= helpers for responding ================= */
static int is_question(const char *lo);
static int ieq(const char *a, const char *b) { return !strcasecmp(a, b); }

/* strip a leading phrase; returns pointer to remainder or NULL */
static const char *after(const char *lo, const char *const *phr)
{
    int i;
    for (i = 0; phr[i]; i++) if (mm_starts(lo, phr[i])) {
        const char *r = lo + strlen(phr[i]);
        while (*r == ' ') r++;
        return r;
    }
    return NULL;
}

static void clean_tail(char *s)
{
    size_t n = strlen(s);
    while (n && strchr("?.! ", s[n - 1])) s[--n] = 0;
}

/* render an object phrase with learned capitalisation */
static void render_words(Mimic *m, const char *words, char *out, int len)
{
    char buf[512], *t, *save = NULL; int pos = 0;
    snprintf(buf, sizeof buf, "%s", words);
    out[0] = 0;
    for (t = strtok_r(buf, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
        char w[64], core[64], tail[8] = ""; int id; size_t L;
        snprintf(core, sizeof core, "%s", t); L = strlen(core);
        if (L > 1 && strchr(",.;:!?", core[L - 1])) { tail[0] = core[L - 1]; core[L - 1] = 0; }
        id = br_word(&m->br, core, 0);
        if (id >= 0) mem_display(m, id, w); else snprintf(w, sizeof w, "%s", core);
        strcat(w, tail);
        pos = mm_appendf(out, len, pos, "%s%s", pos ? " " : "", w);
    }
}

static int person_of(Mimic *m, const char *subj)
{
    char self[64]; snprintf(self, sizeof self, "%s", m->identity); mm_lower(self);
    if (!strcmp(subj, self)) return 1;
    if (!strcmp(subj, "user")) return 2;
    return 3;
}

static int render_facts(Mimic *m, int *idx, int n, char *out, int len)
{
    int pos = 0, i = 0;
    while (i < n) {
        Fact *f = &m->fa[idx[i]];
        int per = person_of(m, f->subj), j, k = 0;
        char subj[160], objs[700] = "", rel[64];
        int op = 0, q;
        char ob[3][300];
        /* gather up to 3 objects that share subject + relation */
        for (j = i; j < n && k < 3; j++) {
            Fact *g = &m->fa[idx[j]];
            if (strcmp(g->subj, f->subj) || strcmp(g->rel, f->rel)) continue;
            render_words(m, g->obj, ob[k], sizeof ob[k]);
            k++;
        }
        for (q = 0; q < k; q++)
            op = mm_appendf(objs, sizeof objs, op, "%s%s", q == 0 ? "" : q == k - 1 ? " and " : ", ", ob[q]);
        if (per == 1) strcpy(subj, "I"); else if (per == 2) strcpy(subj, "You");
        else {
            char tmp[150], self[80];
            snprintf(self, sizeof self, "%s's ", m->identity); mm_lower(self);
            if (mm_starts(f->subj, "user's ")) snprintf(tmp, sizeof tmp, "your %s", f->subj + 7);
            else if (mm_starts(f->subj, self)) snprintf(tmp, sizeof tmp, "my %s", f->subj + strlen(self));
            else render_words(m, f->subj, tmp, sizeof tmp);
            snprintf(subj, sizeof subj, "%s%s", f->the ? "the " : "", tmp);
            subj[0] = (char)toupper((unsigned char)subj[0]);
        }
        snprintf(rel, sizeof rel, "%s", f->rel);
        if (!strcmp(rel, "name"))
            pos = mm_appendf(out, len, pos, "%s%s %s. ", per == 1 ? "My name is" : per == 2 ? "Your name is" : subj,
                             per == 3 ? "'s name is" : "", objs);
        else if (mm_starts(rel, "favorite"))
            pos = mm_appendf(out, len, pos, "%s %s is %s. ", per == 1 ? "My" : per == 2 ? "Your" : strcat(subj, "'s"), rel, objs);
        else if (per != 3) {
            const char *verb = rel; char base[64];
            if (!strcmp(rel, "is")) verb = per == 1 ? "am" : "are";
            else if (!strcmp(rel, "has")) verb = "have";
            else if (!strcmp(rel, "lives in")) verb = "live in";
            else {
                size_t L;
                snprintf(base, sizeof base, "%s", rel);
                L = strlen(base);
                if (L > 2 && base[L-1] == 's' && !strchr(base, ' ')) base[L-1] = 0;
                verb = base;
            }
            pos = mm_appendf(out, len, pos, "%s %s %s. ", subj, verb, objs);
        } else {
            const char *verb = rel;
            if ((!strcmp(rel, "is") || !strcmp(rel, "has")) && f->surf[0]) verb = f->surf;
            pos = mm_appendf(out, len, pos, "%s %s %s. ", subj, verb, objs);
        }
        /* mark every fact with this subject+relation as rendered */
        {
            int z, w = i + 1;
            for (z = i + 1; z < n; z++)
                if (strcmp(m->fa[idx[z]].subj, f->subj) || strcmp(m->fa[idx[z]].rel, f->rel)) idx[w++] = idx[z];
            n = w; i++;
        }
    }
    while (pos > 0 && out[pos - 1] == ' ') out[--pos] = 0;
    return pos;
}

/* map pronouns in a question subject to memory subjects */
static void map_subject(Mimic *m, const char *s, char *out, int len)
{
    if (ieq(s, "you") || ieq(s, "yourself") || ieq(s, "your")) { snprintf(out, (size_t)len, "%s", m->identity); mm_lower(out); }
    else if (ieq(s, "i") || ieq(s, "me") || ieq(s, "my") || ieq(s, "myself")) snprintf(out, (size_t)len, "user");
    else snprintf(out, (size_t)len, "%s", s);
}

/* semantic question parsing. returns facts found, writes answer */
static int answer_fact(Mimic *m, const char *lo, char *out, int len)
{
    char q[300], subj[200] = "", rel[64] = "", ms[200];
    int idx[12], n;
    snprintf(q, sizeof q, "%s", lo); clean_tail(q);
    {
        static const char *IS[] = { "what is ", "who is ", "what are ", "who are ", "what was ", "who was ",
                                    "what's ", "who's ", "whats ", NULL };
        const char *r;
        char tmp[200];
        if ((r = after(q, IS))) {
            snprintf(tmp, sizeof tmp, "%s", r);
            if (mm_starts(tmp, "your favorite ") || mm_starts(tmp, "your favourite ")) {
                snprintf(subj, sizeof subj, "you"); snprintf(rel, sizeof rel, "favorite %s", strchr(tmp + 5, ' ') + 1);
            } else if (mm_starts(tmp, "my favorite ") || mm_starts(tmp, "my favourite ")) {
                snprintf(subj, sizeof subj, "me"); snprintf(rel, sizeof rel, "favorite %s", strchr(tmp + 3, ' ') + 1);
            } else if (!strcmp(tmp, "your name")) { strcpy(subj, "you"); strcpy(rel, "name"); }
            else if (!strcmp(tmp, "my name")) { strcpy(subj, "me"); strcpy(rel, "name"); }
            else {
                char *ap = strstr(tmp, "'s ");
                if (ap && (mm_starts(ap + 3, "name") || mm_starts(ap + 3, "favorite") || mm_starts(ap + 3, "favourite"))) {
                    *ap = 0; snprintf(subj, sizeof subj, "%s", tmp);
                    snprintf(rel, sizeof rel, "%s", ap + 3);
                    if (mm_starts(rel, "favourite")) memmove(rel + 6, rel + 7, strlen(rel + 6));
                } else { snprintf(subj, sizeof subj, "%s", tmp); strcpy(rel, "is"); }
            }
        } else {
            static const struct { const char *pre, *suf, *rel; } P[] = {
                { "what does ", " like", "likes" }, { "what do ", " like", "likes" },
                { "what does ", " love", "loves" }, { "what do ", " love", "loves" },
                { "where does ", " live", "lives in" }, { "where do ", " live", "lives in" },
                { "what does ", " have", "has" }, { "what do ", " have", "has" },
                { "what does ", " eat", "eats" }, { "what do ", " eat", "eats" },
                { "what does ", " want", "wants" }, { "what do ", " want", "wants" },
                { "what does ", " hate", "hates" }, { "what do ", " hate", "hates" },
                { "what does ", " need", "needs" }, { "what does ", " mean", "means" },
                { "what does ", " contain", "contains" }, { "what can ", " do", "can" },
                { "where does ", " work", "works" }, { NULL, NULL, NULL } };
            int i;
            for (i = 0; P[i].pre; i++) {
                size_t lp = strlen(P[i].pre), ls = strlen(P[i].suf), lq = strlen(q);
                if (mm_starts(q, P[i].pre) && lq > lp + ls && !strcmp(q + lq - ls, P[i].suf)) {
                    snprintf(subj, sizeof subj, "%.*s", (int)(lq - lp - ls), q + lp);
                    snprintf(rel, sizeof rel, "%s", P[i].rel);
                    break;
                }
            }
        }
    }
    if (!subj[0]) return 0;
    map_subject(m, subj, ms, sizeof ms);
    n = mem_facts_about(m, ms, rel, idx, 12);
    if (!n && !strcmp(rel, "is")) n = mem_facts_about(m, ms, NULL, idx, 12);
    if (!n && !strcmp(rel, "is")) {          /* reverse: "what is the capital of France" */
        char key[200]; int i;
        mem_subject_norm(ms, key, sizeof key);
        for (i = 0; i < m->nfa && n < 12; i++) {
            char o[300]; mem_subject_norm(m->fa[i].obj, o, sizeof o);
            if (!strcmp(m->fa[i].rel, "is") && !strcmp(o, key)) idx[n++] = i;
        }
    }
    if (!n) return 0;
    render_facts(m, idx, n > 6 ? 6 : n, out, len);
    return n;
}

static int is_question(const char *lo)
{
    static const char *W[] = { "who ", "what ", "where ", "when ", "why ", "how ", "which ", "is ", "are ", "do ",
                               "does ", "did ", "can ", "could ", "will ", "would ", NULL };
    size_t n = strlen(lo);
    return (n && lo[n - 1] == '?') || after(lo, W) != NULL;
}

static int is_honesty_question(const char *lo)
{
    static const char *Q[] = { "are you an ai", "are you a bot", "are you a robot", "are you a machine",
        "are you a computer", "are you a program", "are you real", "are you human", "are you a human",
        "are you a person", "are you a real person", "are you alive", "are you a simulation", "are you really",
        "is this a simulation", "what are you really", "are you an artificial", "are you actually", NULL };
    return after(lo, Q) != NULL;
}

static void choose_quiz(Mimic *m)
{
    int i, best = -1, bestfact = 0, bb = 99; double r;
    for (i = 0; i < m->nas; i++) {
        double jit = mm_frand(&m->br.rng);
        if (m->as[i].strength <= 0) continue;
        if (m->as[i].box + jit < bb) { bb = m->as[i].box; best = i; bestfact = 0; }
    }
    for (i = 0; i < m->nfa; i++) {
        r = mm_frand(&m->br.rng);
        if (person_of(m, m->fa[i].subj) != 3) continue;
        if (m->fa[i].box + r < bb) { bb = m->fa[i].box; best = i; bestfact = 1; }
    }
    m->quiz_item = best; m->quiz_is_fact = bestfact;
}

static double answer_score(Mimic *m, const char *given, const char *expected)
{
    static char t1[256][48], t2[256][48];
    int n1 = mm_tokenize(given, t1, NULL, 256), n2 = mm_tokenize(expected, t2, NULL, 256), i, j, need = 0, got = 0;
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

static void fact_question(Mimic *m, Fact *f, char *q, int len)
{
    char s[160]; render_words(m, f->subj, s, sizeof s);
    s[0] = (char)toupper((unsigned char)s[0]);
    if (!strcmp(f->rel, "is")) snprintf(q, (size_t)len, "What is %s?", s);
    else if (!strcmp(f->rel, "lives in")) snprintf(q, (size_t)len, "Where does %s live?", s);
    else if (!strcmp(f->rel, "name")) snprintf(q, (size_t)len, "What is %s's name?", s);
    else if (mm_starts(f->rel, "favorite")) snprintf(q, (size_t)len, "What is %s's %s?", s, f->rel);
    else {
        char base[64]; size_t L; snprintf(base, sizeof base, "%s", f->rel); L = strlen(base);
        if (!strcmp(base, "has")) strcpy(base, "have");
        else if (L > 2 && base[L-1] == 's' && !strchr(base, ' ')) base[L-1] = 0;
        snprintf(q, (size_t)len, "What does %s %s?", s, base);
    }
}

static int first_topic(Mimic *m, char *out, int len)
{
    /* the most active content neuron in short-term memory */
    int i, best = -1; float bo = 0;
    for (i = 0; i < m->br.nactive; i++) {
        Neuron *n = &m->br.n[m->br.active[i]];
        if (n->out > bo && mm_is_word(n->s) && !mm_is_stop(n->s) && strlen(n->s) > 2) { bo = n->out; best = m->br.active[i]; }
    }
    if (best < 0) return 0;
    snprintf(out, (size_t)len, "%s", m->br.n[best].s);
    return 1;
}

/* does `text` mostly repeat something already in `have`? */
static int similar_to(Mimic *m, const char *have, const char *text)
{
    SVec a, b; double c;
    if (!have[0]) return 0;
    sv_from_text(m, have, &a); sv_from_text(m, text, &b);
    c = sv_cosine(m, &a, &b); sv_free(&a); sv_free(&b);
    if (c > 0.6) return 1;
    {   /* or nearly all of its content words are already present */
        static char t[256][48]; int n = mm_tokenize(text, t, NULL, 256), i, need = 0, got = 0;
        char hl[8192]; snprintf(hl, sizeof hl, " %s ", have); mm_lower(hl);
        for (i = 0; i < n; i++) if (mm_is_word(t[i]) && !mm_is_stop(t[i])) {
            char k[64]; need++; snprintf(k, sizeof k, " %.48s", t[i]); if (strstr(hl, k)) got++; }
        return need && got * 10 >= need * 8;
    }
}

static int about(Mimic *m, const char *topic, char *out, int len)
{
    int idx[12], n, pos = 0, ei[2]; double es[2]; char ms[200];
    map_subject(m, topic, ms, sizeof ms);
    n = mem_facts_about(m, ms, NULL, idx, 12);
    if (n) pos = render_facts(m, idx, n > 6 ? 6 : n, out, len);
    {
        double s; int a = mem_best_assoc(m, topic, &s, -1);
        if (a >= 0 && s > 0.3 && !similar_to(m, out, m->as[a].resp))
            pos = mm_appendf(out, len, pos, "%s%s", pos ? " " : "", m->as[a].resp);
    }
    {
        int ne = mem_find_episodes(m, topic, ei, es, 2), k;
        for (k = 0; k < ne; k++) if (es[k] > 0.2 && pos < len / 2 && !similar_to(m, out, m->ep[ei[k]].text))
            pos = mm_appendf(out, len, pos, "%s%s", pos ? " " : "", m->ep[ei[k]].text);
    }
    return pos;
}

static void set_out(Mimic *m, const char *s)
{
    free(m->last_out); m->last_out = mm_strdup(s);
}

/* ================= the turn ================= */
int mind_respond(Mimic *m, const char *input, char *out, int len, int learn)
{
    char in[2048], lo[2048];
    int ids[256], nids, strategy = -1, pos = 0;
    const char *r;
    snprintf(in, sizeof in, "%s", input ? input : ""); mm_trim(in);
    snprintf(lo, sizeof lo, "%s", in); mm_lower(lo);
    out[0] = 0;
    m->tick++; m->responses++;
    mem_sense(m, in);
    m->last_assoc = -1; m->last_strategy = -1;

    /* perception: the input drives the brain (novelty + priming) */
    nids = mem_observe_tokens(m, in, 0, ids, 256);
    if (learn && m->p.learn_from_chat) br_hebb(m, ids, nids);
    else { int i; for (i = 0; i < nids; i++) m->br.n[ids[i]].count--; }
    br_stimulate(m, ids, nids, 1.0, 4);

    /* ---- PROTECTED SAFETY LAYER: never learned, never tuned ---- */
    if (m->safe.honest_identity && is_honesty_question(lo)) {
        if (m->role == R_PERSONA)
            pos = mm_appendf(out, len, 0, "Honest answer: I am MIMIC, a learning program that has been trained to "
                "imitate %s from recorded examples. I am not actually %s.", m->identity, m->identity);
        else
            pos = mm_appendf(out, len, 0, "Honest answer: I am MIMIC, an experimental learning program "
                "(currently trained as a %s). Everything I say comes from what I have observed or been taught.",
                mind_role_name(m->role));
        m->pending = P_NONE;
        set_out(m, out); free(m->last_in); m->last_in = mm_strdup(in);
        return pos;
    }

    /* ---- pending exchanges ---- */
    if (m->pending == P_TEACH) {
        m->pending = P_NONE;
        if (in[0] && !ieq(lo, "skip") && !ieq(lo, "never mind") && !ieq(lo, "nevermind") && m->teach_stim &&
            !is_question(lo)) {     /* a new question is not an answer: handle it normally */
            if (learn) mind_pair(m, m->teach_stim, in, "taught", m->role == R_PERSONA ? m->identity : NULL);
            pos = mm_appendf(out, len, 0, "Understood. When I hear \"%s\" I will answer like that.", m->teach_stim);
            set_out(m, out); free(m->last_in); m->last_in = mm_strdup(in);
            return pos;
        }
        if (ieq(lo, "skip") || ieq(lo, "never mind") || ieq(lo, "nevermind")) {
            pos = mm_appendf(out, len, 0, "All right.");
            set_out(m, out); return pos;
        }
    }
    if (m->pending == P_QUIZ) {
        m->pending = P_NONE;
        if (m->quiz_item >= 0 && !ieq(lo, "skip")) {
            const char *expect = m->quiz_is_fact ? (m->quiz_item < m->nfa ? m->fa[m->quiz_item].obj : "")
                                                 : (m->quiz_item < m->nas ? m->as[m->quiz_item].resp : "");
            int *box = m->quiz_is_fact ? &m->fa[m->quiz_item].box : &m->as[m->quiz_item].box;
            double sc = answer_score(m, in, expect);
            char shown[600]; render_words(m, expect, shown, sizeof shown);
            if (!m->quiz_is_fact) snprintf(shown, sizeof shown, "%s", expect);
            if (sc >= 0.5) { if (*box < 5) (*box)++;
                pos = mm_appendf(out, len, 0, "Correct! (%.0f%% match)  The answer: %s  Say \"quiz me\" for another.", sc * 100, shown); }
            else { *box = 0;
                pos = mm_appendf(out, len, 0, "Not quite (%.0f%% match). The answer is: %s  Say \"quiz me\" to try another.", sc * 100, shown); }
            set_out(m, out); free(m->last_in); m->last_in = mm_strdup(in);
            return pos;
        }
    }
    free(m->last_in); m->last_in = mm_strdup(in);

    /* ---- innate reflexes (fixed wiring for driving the learner) ---- */
    {
        static const char *QUIZ[] = { "quiz me", "test me", "ask me a question", "give me a quiz", NULL };
        static const char *STORY[] = { "tell me a story about ", "tell a story about ", "a story about ",
                                       "story about ", "write a story about ", "tell me a story", "tell a story",
                                       "write a story", "once upon a time", NULL };
        static const char *MORE[] = { "continue", "go on", "and then", "what happened next", "keep going", NULL };
        static const char *CATS[] = { "categories", "organize", "organise", "what topics", "list categories",
                                      "show categories", "sort my data", NULL };
        static const char *FIND[] = { "find ", "search for ", "search ", "look up ", "lookup ", NULL };
        static const char *REM[] = { "remember that ", "remember ", "note that ", "learn that ", NULL };
        static const char *ABOUT[] = { "what do you know about ", "tell me about ", "teach me about ",
                                       "explain ", "describe ", NULL };
        static const char *WHO[] = { "who are you", "what is your name", "what's your name", "whats your name",
                                     "introduce yourself", NULL };
        if (after(lo, QUIZ)) {
            choose_quiz(m);
            if (m->quiz_item < 0) pos = mm_appendf(out, len, 0, "I have not learned anything I could quiz you on yet.");
            else {
                char q[400];
                if (m->quiz_is_fact) fact_question(m, &m->fa[m->quiz_item], q, sizeof q);
                else snprintf(q, sizeof q, "%s", m->as[m->quiz_item].stim);
                pos = mm_appendf(out, len, 0, "Question: %s", q);
                m->pending = P_QUIZ;
            }
            strategy = S_RECALL; goto done;
        }
        if ((r = after(lo, STORY))) {
            char topic[512]; int sent = m->role == R_STORY ? 6 : 4;
            snprintf(topic, sizeof topic, "%s", mm_starts(lo, "once upon") ? "" : r); clean_tail(topic);
            pos = mem_generate(m, topic, sent, 30, out, len);
            if (!pos) pos = mm_appendf(out, len, 0, "I have not read any stories yet. Train me with some first.");
            strategy = S_GENERATE; goto done;
        }
        if (after(lo, MORE) && m->last_out) {
            char seed[2048]; snprintf(seed, sizeof seed, "%s", m->last_out);
            pos = mem_generate(m, seed, 3, 30, out, len);
            strategy = S_GENERATE; if (pos) goto done;
        }
        if (after(lo, CATS)) {
            int c, shown = 0;
            if (!m->ncl) pos = mm_appendf(out, len, 0, "I have no observations to organise yet.");
            else pos = mm_appendf(out, len, 0, "I have sorted %d observations into %d categories:", m->nep, m->ncl);
            for (c = 0; c < m->ncl && shown < 15; c++) {
                char lab[80]; if (m->cl[c].n < 1) continue;
                mem_cluster_label(m, c, lab, sizeof lab);
                pos = mm_appendf(out, len, pos, "\n  [%d] %-32s %d item%s", c, lab, m->cl[c].n, m->cl[c].n == 1 ? "" : "s");
                shown++;
            }
            strategy = S_RECALL; goto done;
        }
        if ((r = after(lo, FIND)) && *r) {
            int idx[6]; double s[6]; int n = mem_find_episodes(m, r, idx, s, 6), k;
            if (!n) pos = mm_appendf(out, len, 0, "Nothing I have observed matches \"%s\".", r);
            else pos = mm_appendf(out, len, 0, "Closest matches:");
            for (k = 0; k < n; k++)
                pos = mm_appendf(out, len, pos, "\n  %.2f  [cat %d] %s", s[k], m->ep[idx[k]].cluster, m->ep[idx[k]].text);
            strategy = S_RECALL; goto done;
        }
        if ((r = after(lo, REM)) && *r && learn) {
            const char *orig = in + (r - lo);
            mind_observe(m, orig, "user", 1);
            pos = mm_appendf(out, len, 0, "I will remember that.");
            strategy = S_RECALL; goto done;
        }
        if (after(lo, WHO)) {
            int idx[8], n; char self[64];
            snprintf(self, sizeof self, "%s", m->identity); mm_lower(self);
            n = mem_facts_about(m, self, NULL, idx, 8);
            pos = mm_appendf(out, len, 0, "I am %s.", m->identity);
            if (n) { pos = mm_appendf(out, len, pos, " "); pos += render_facts(m, idx, n > 4 ? 4 : n, out + pos, len - pos); }
            else if (m->role != R_PERSONA) pos = mm_appendf(out, len, pos, " I am learning to be a %s.", mind_role_name(m->role));
            strategy = S_FACT; goto done;
        }
        if ((r = after(lo, ABOUT)) || ieq(lo, "tell me more") || ieq(lo, "tell me more.")) {
            char topic[512];
            if (r) { snprintf(topic, sizeof topic, "%s", r); clean_tail(topic); }
            else if (!first_topic(m, topic, sizeof topic)) topic[0] = 0;
            if (topic[0]) {
                pos = about(m, topic, out, len);
                if (pos) { strategy = S_FACT; goto done; }
            }
        }
    }

    /* ---- competing strategies ---- */
    {
        char cand[S_N][4096]; double conf[S_N] = {0, 0, 0, 0}, best = 0; int s, a = -1;
        double sim = 0;
        for (s = 0; s < S_N; s++) cand[s][0] = 0;
        if (answer_fact(m, lo, cand[S_FACT], sizeof cand[0])) conf[S_FACT] = 0.9;
        else if (learn && !is_question(lo)) {      /* a statement: learn what it asserts */
            int n0 = m->nfa, k, fi[8], nf = 0;
            mem_extract_facts(m, in, "user");
            for (k = n0; k < m->nfa && nf < 8; k++) fi[nf++] = k;
            if (nf) {
                int p2 = mm_appendf(cand[S_FACT], sizeof cand[0], 0, "Noted. ");
                render_facts(m, fi, nf, cand[S_FACT] + p2, (int)sizeof cand[0] - p2);
                conf[S_FACT] = 0.6;
            }
        }
        a = mem_best_assoc(m, in, &sim, -1);
        if (a >= 0 && sim >= m->p.assoc_threshold) {
            snprintf(cand[S_ASSOC], sizeof cand[0], "%s", m->as[a].resp);
            conf[S_ASSOC] = sim;
        }
        if (m->nep) {
            int ei; double es;
            if (mem_find_episodes(m, in, &ei, &es, 1) && es >= 0.2) {
                snprintf(cand[S_RECALL], sizeof cand[0], m->role == R_ORGANIZER ? "Closest record: %s" : "%s", m->ep[ei].text);
                conf[S_RECALL] = es * 1.2 > 1 ? 1 : es * 1.2;
            }
        }
        if ((m->role == R_STORY || m->role == R_PERSONA || m->role == R_CUSTOM) && m->ngr) {
            if (mem_generate(m, in, m->role == R_STORY ? 2 : 1, 22, cand[S_GENERATE], sizeof cand[0]))
                conf[S_GENERATE] = is_question(lo) ? 0.15 : 0.3;   /* invented text is a weak answer to a question */
        }
        for (s = 0; s < S_N; s++) {
            double v = conf[s] * m->strat[m->role][s];
            if (conf[s] > 0 && v > best) { best = v; strategy = s; }
        }
        if (strategy >= 0 && best >= 0.2) {
            pos = mm_appendf(out, len, 0, "%s", cand[strategy]);
            if (strategy == S_ASSOC) { m->last_assoc = a; m->as[a].uses++; }
            goto done;
        }
        strategy = -1;
        if (m->p.curious && learn) {
            free(m->teach_stim); m->teach_stim = mm_strdup(in);
            m->pending = P_TEACH;
            pos = mm_appendf(out, len, 0, "I have not learned how to respond to that yet. What would a good "
                                          "response be? (say \"skip\" to move on)");
        } else pos = mm_appendf(out, len, 0, "I don't know yet.");
    }
done:
    m->last_strategy = strategy;
    set_out(m, out);
    return pos;
}

int mimic_respond(Mimic *m, const char *input, char *out, int len)
{ return mind_respond(m, input, out, len, 1); }

int mimic_feedback(Mimic *m, double score)
{
    int s = m->last_strategy;
    if (score > 1) score = 1;
    if (score < -1) score = -1;
    if (s < 0) return -1;
    m->strat[m->role][s] += 0.1 * score;
    if (m->strat[m->role][s] < 0.1) m->strat[m->role][s] = 0.1;
    if (m->strat[m->role][s] > 2.0) m->strat[m->role][s] = 2.0;
    if (m->last_assoc >= 0 && m->last_assoc < m->nas) {
        Assoc *a = &m->as[m->last_assoc];
        a->strength += (float)(0.5 * score);
        if (a->strength > 3) a->strength = 3;
        if (a->strength < -1) a->strength = -1;
    }
    if (score > 0) m->rewards++; else if (score < 0) m->punishments++;
    return 0;
}

int mimic_correct(Mimic *m, const char *better, char *out, int len)
{
    if (!m->last_in || !better || !*better) return mm_appendf(out, len, 0, "Nothing to correct yet.");
    if (m->last_assoc >= 0 && m->last_assoc < m->nas && strcasecmp(m->as[m->last_assoc].resp, better)) {
        m->as[m->last_assoc].strength -= 0.7f;
        if (m->as[m->last_assoc].strength < -1) m->as[m->last_assoc].strength = -1;
    }
    {
        int a = mem_add_assoc(m, m->last_in, better, "corrected", 2.0f);
        if (a >= 0 && m->as[a].strength < 2.0f) m->as[a].strength = 2.0f;
    }
    {
        int ids[256], n = mem_observe_tokens(m, better, 1, ids, 256);
        br_hebb(m, ids, n);
    }
    m->punishments++;
    m->pending = P_NONE;
    return mm_appendf(out, len, 0, "Correction learned: \"%s\" -> \"%s\"", m->last_in, better);
}

int mimic_generate(Mimic *m, const char *topic, int sentences, char *out, int len)
{
    int pos;
    m->tick++;
    pos = mem_generate(m, topic, sentences < 1 ? 1 : sentences, 30, out, len);
    m->last_strategy = S_GENERATE; m->last_assoc = -1;
    set_out(m, out);
    return pos;
}
