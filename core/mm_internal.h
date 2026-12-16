/*
 * MM_INTERNAL.H -- private structures of the MIMIC core.
 *
 * Module map (each file documents inputs, outputs and memory use):
 *   mm_util.c    strings, hashing, tokenizer, sparse vectors, hash map
 *   mm_brain.c   virtual analog neural layer: one leaky-integrator neuron per
 *                learned concept, Hebbian synapses, habituation, noise,
 *                plus the isolated laboratory network used by experiments
 *   mm_memory.c  sensory buffer, short-term context, episodic long-term
 *                memory, associative memory, procedural (sequence) memory,
 *                semantic facts, unsupervised clustering, consolidation
 *   mm_mind.c    decision engine: roles, strategies, reinforcement,
 *                teaching, quizzing, storytelling, persona self-model
 *   mm_store.c   persistence (plain-text brain files), training-file parser,
 *                evaluation, reports, console commands, self-tuning
 */
#ifndef MM_INTERNAL_H
#define MM_INTERNAL_H

#include <stdint.h>
#include <stdio.h>
#include "mimic.h"

/* ---- portability: the core builds with any C99 compiler on Unix and,
 *      through MinGW, on Windows (where a few POSIX routines are missing) */
#ifdef _WIN32
#include <sys/types.h>
ssize_t mm_getline(char **line, size_t *cap, FILE *f);
char   *mm_strtok_r(char *s, const char *delim, char **save);
#define getline  mm_getline
#define strtok_r mm_strtok_r
#endif

#define MM_VERSION   "MIMIC-79 core r2.0"
#define MM_FILEMAGIC "MIMIC-BRAIN 2"
#define MM_SENSE_N   8          /* sensory buffer depth (raw inputs)     */
#define MM_MAXTOK    4096       /* tokens per observation                */
#define MM_ORDER     3          /* highest procedural (n-gram) order     */
#define MM_BOS       0          /* word id 0 = sentence boundary marker  */
#define MM_PAR       1          /* word id 1 = start of a whole passage   */

/* ---------- generic containers ---------- */
typedef struct { uint64_t *keys; int *vals; int cap, n; } HMap;

typedef struct { uint32_t key; float w; } Feat;        /* sparse feature  */
typedef struct { Feat *f; int n; } SVec;                /* sorted by key   */

/* ---------- virtual brain ---------- */
typedef struct {
    char    *s;          /* lowercase form                                */
    int      count;      /* total exposures                               */
    int      caps;       /* capitalised mid-sentence (proper noun vote)   */
    int      mid;        /* occurrences not at a sentence start           */
    float    V;          /* integrator voltage (state of the capacitor)   */
    float    out;        /* comparator output, 0..1                       */
    float    hab;        /* habituation gain 0..1 (1 = fresh)             */
    uint32_t last;       /* tick of last external stimulation             */
    int     *syn; int nsyn, capsyn;   /* indices into Brain.syn           */
} Neuron;

typedef struct { int a, b; float w; } Synapse;

typedef struct {
    Neuron  *n;  int nn, capn;
    Synapse *syn; int ns, caps;
    HMap     wordmap;    /* string hash -> neuron id                      */
    HMap     synmap;     /* (a,b) -> synapse index                        */
    int     *active; int nactive;      /* neurons touched by last stimulation */
    double   last_novelty;
    uint32_t rng;
} Brain;

/* ---------- memories ---------- */
typedef struct {
    char *stim, *resp; SVec v;
    float strength;      /* reinforcement-adjusted value                  */
    int   uses, box;     /* box = Leitner box for teacher role            */
    uint32_t tick;
    char  src[24];       /* observed / taught / corrected / transcript... */
} Assoc;

typedef struct { char *text; SVec v; uint32_t tick; int cluster; char src[24]; } Episode;
typedef struct { char *subj, *rel, *obj; float conf; int count, box; uint32_t tick;
                 char surf[12]; int the; } Fact;   /* surf: verb as observed; the: subject had 'the' */
typedef struct { SVec c; int n; char label[80]; } Cluster;
typedef struct { int order; int ctx[MM_ORDER]; int *next, *cnt; int n, cap, total; } Gram;

typedef struct { char *kind; int trials; char *summary; uint32_t tick; } ExpRecord;

enum { R_STORY, R_TEACHER, R_HELPER, R_ORGANIZER, R_PERSONA, R_CUSTOM, R_N };
enum { S_ASSOC, S_FACT, S_GENERATE, S_RECALL, S_N };
enum { P_NONE, P_TEACH, P_QUIZ };

typedef struct {
    double eta_hebb, syn_decay, hab_rate, hab_recover, noise;
    double temperature, assoc_threshold, spread_gain, cluster_threshold;
    double prime_gain, learn_from_chat;
    int    curious;
} Params;

typedef struct {
    char consent[512];         /* consent statement for persona training  */
    int  honest_identity;      /* fixed at 1: cannot be learned away      */
} Safety;

struct Mimic {
    char   identity[64];
    int    role;
    Params p;
    Safety safe;
    Brain  br;
    HMap   stemdf;     uint64_t ndocs;    /* stem document frequency       */
    Assoc  *as;  int nas,  capas;
    Episode*ep;  int nep,  capep;
    Fact   *fa;  int nfa,  capfa;
    Cluster*cl;  int ncl,  capcl;
    Gram   *gr;  int ngr,  capgr;  HMap grammap;
    ExpRecord *ex; int nex, capex;
    char  *sense[MM_SENSE_N]; int sense_pos;
    double strat[R_N][S_N];             /* learned strategy values       */
    /* state of the conversation */
    uint32_t tick;
    int    pending, quiz_item, quiz_is_fact;
    char  *last_in, *last_out, *teach_stim;
    int    last_assoc, last_strategy;
    /* statistics */
    long   pred_total, pred_hit; double pred_ema;
    long   observations, responses, rewards, punishments;
    char   tune_log[1024];
};

/* ---------- mm_util.c ---------- */
char    *mm_strdup(const char *s);
void     mm_lower(char *s);
void     mm_trim(char *s);
uint64_t mm_hash(const char *s);
uint32_t mm_stemkey(const char *w);
uint32_t mm_rand(uint32_t *st);
double   mm_frand(uint32_t *st);
int      mm_appendf(char *out, int len, int pos, const char *fmt, ...);
int      mm_tokenize(const char *text, char toks[][48], int *capflag, int max);
int      mm_is_word(const char *t);
int      mm_is_stop(const char *w);
void     mm_stem(const char *w, char *out);
int      mm_starts(const char *s, const char *prefix);
void     hm_init(HMap *h);
void     hm_free(HMap *h);
int      hm_get(const HMap *h, uint64_t key);     /* -1 if absent */
void     hm_put(HMap *h, uint64_t key, int val);
void     sv_free(SVec *v);
SVec     sv_copy(const SVec *v);
void     sv_from_text(Mimic *m, const char *text, SVec *out);
double   sv_cosine(Mimic *m, const SVec *a, const SVec *b);
double   sv_cosine_m(Mimic *m, const SVec *a, const SVec *b, int words_only);
void     sv_add_scaled(SVec *acc, const SVec *b, float s, int maxn);
double   mm_idf(Mimic *m, uint32_t key);
void    *mm_grow(void *p, int *cap, int need, size_t elem);

/* ---------- mm_brain.c ---------- */
void   br_init(Brain *b);
void   br_free(Brain *b);
int    br_word(Brain *b, const char *w, int create);
int    br_syn(Brain *b, int a, int c, int create);
void   br_hebb(Mimic *m, const int *ids, int n);
double br_stimulate(Mimic *m, const int *ids, int n, double amp, int steps);
void   br_decay(Mimic *m, int *pruned);
void   br_reset_habituation(Brain *b);
int    br_neighbors(Brain *b, int id, int *out, float *w, int max);
int    br_trace(Mimic *m, int id, char *out, int len);
int    br_experiment(Mimic *m, const char *kind, int trials, FILE *log, char *out, int len);

/* ---------- mm_memory.c ---------- */
void   mem_sense(Mimic *m, const char *raw);
int    mem_observe_tokens(Mimic *m, const char *text, int learn_seq, int *ids_out, int maxids);
int    mem_add_assoc(Mimic *m, const char *stim, const char *resp, const char *src, float strength);
int    mem_best_assoc(Mimic *m, const char *query, double *sim, int exclude);
void   mem_query_vec(Mimic *m, const char *text, SVec *out);
int    mem_add_episode(Mimic *m, const char *text, const char *src);
int    mem_find_episodes(Mimic *m, const char *query, int *idx, double *sims, int max);
void   mem_extract_facts(Mimic *m, const char *text, const char *speaker);
int    mem_add_fact(Mimic *m, const char *s, const char *r, const char *o, float conf);
int    mem_facts_about(Mimic *m, const char *subj, const char *rel, int *idx, int max);
void   mem_cluster_episode(Mimic *m, int e);
void   mem_recluster(Mimic *m);
int    mem_consolidate(Mimic *m, char *out, int len);
int    mem_generate(Mimic *m, const char *topic, int sentences, int maxwords, char *out, int len);
Gram  *mem_gram(Mimic *m, int order, const int *ctx, int create);
void   mem_free_all(Mimic *m);
const char *mem_word(Mimic *m, int id);
void   mem_display(Mimic *m, int id, char *buf);
void   mem_cluster_label(Mimic *m, int c, char *buf, int len);
int    mem_forget(Mimic *m, const char *what, int i);
void   gram_add(Gram *g, int next, int c);
void   mem_subject_norm(const char *in, char *out, int len);

/* ---------- mm_mind.c ---------- */
const char *mind_role_name(int r);
int    mind_role_from(const char *s);
void   mind_default_strategy(Mimic *m);
void   mind_default_params(Params *p);
int    mind_respond(Mimic *m, const char *input, char *out, int len, int learn);
int    mind_observe(Mimic *m, const char *text, const char *speaker, int as_episode);
int    mind_pair(Mimic *m, const char *stim, const char *resp, const char *src, const char *speaker);
extern const char *STRAT_NAME[S_N];

#endif
