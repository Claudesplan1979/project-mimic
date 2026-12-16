/*
 * MIMIC.H  --  PUBLIC INTERFACE TO THE MIMIC CORE (C LAYER)
 *
 * PROJECT MIMIC, ADAPTIVE INTELLIGENCE LABORATORY
 *
 * This is the only boundary between the C core (neural simulation, memory,
 * signal handling) and the Pascal supervisor (hub, curricula, catalogs).
 * Every routine uses plain C types: int, double and NUL-terminated char
 * buffers that the caller owns. That keeps the interface callable from
 * Pascal ("cdecl; external") the way a 1979 lab would have linked a Pascal
 * monitor to C/assembly routines, and from any modern language as well.
 *
 * OUTPUT CONVENTION: routines that produce text write at most `len` bytes
 * (including the terminating NUL) into `out` and return the number of
 * characters written, or a negative value on error.
 */
#ifndef MIMIC_H
#define MIMIC_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Mimic Mimic;

/* ---- lifetime ------------------------------------------------------- */
Mimic *mimic_create(const char *identity);           /* fresh, untrained */
void   mimic_destroy(Mimic *m);
int    mimic_save(Mimic *m, const char *path);       /* 0 = ok */
Mimic *mimic_load(const char *path);                 /* NULL = failure */
const char *mimic_version(void);

/* ---- role and identity ---------------------------------------------- */
/* roles: storyteller, teacher, helper, organizer, persona, custom */
int  mimic_set_role(Mimic *m, const char *role);
int  mimic_set_identity(Mimic *m, const char *name);
/* Consent statement for training on a real person's speech or behavior. */
int  mimic_set_consent(Mimic *m, const char *statement);

/* ---- observation (learning by exposure) ------------------------------ */
/* passive observation of text: sequences, facts, associations, episodes */
int  mimic_observe_text(Mimic *m, const char *text, const char *speaker);
/* an observed interaction: somebody said `stimulus`, somebody replied `response` */
int  mimic_observe_pair(Mimic *m, const char *stimulus, const char *response,
                        const char *source);
/* a single data record (organizer); becomes one episode, clustered */
int  mimic_observe_record(Mimic *m, const char *record);
/* parse a training file (format: docs/TRAINING.md). report gets a summary */
int  mimic_train_file(Mimic *m, const char *path, char *out, int len);

/* ---- interaction ----------------------------------------------------- */
int  mimic_respond(Mimic *m, const char *input, char *out, int len);
/* reinforcement on the last response: +1 good, -1 bad, fractional ok */
int  mimic_feedback(Mimic *m, double score);
/* correction: "this is what you should have said" to the last input */
int  mimic_correct(Mimic *m, const char *better, char *out, int len);
/* free generation (storytelling), optionally about a topic */
int  mimic_generate(Mimic *m, const char *topic, int sentences, char *out, int len);

/* ---- maintenance, experiments, inspection ----------------------------- */
int  mimic_sleep(Mimic *m, char *out, int len);          /* consolidation */
int  mimic_self_tune(Mimic *m, char *out, int len);      /* tested parameter change */
/* kinds: habituation, conditioning, propagation, variability */
int  mimic_experiment(Mimic *m, const char *kind, int trials,
                      const char *logpath, char *out, int len);
/* score the mind against Q:/A: pairs in a file without learning from it */
int  mimic_evaluate_file(Mimic *m, const char *path, char *out, int len);
/* what: stats, params, assoc, facts, clusters, episodes, find <words>,
 *       word <w>, trace <w>, neurons, synapses, experiments, safety, memory */
int  mimic_report(Mimic *m, const char *what, char *out, int len);
/* low-level console commands: set <param> <v>, forget assoc|fact|episode <n>,
 * curious on|off, reset-habituation */
int  mimic_command(Mimic *m, const char *line, char *out, int len);

/* one-line status for display panels */
int  mimic_status_line(Mimic *m, char *out, int len);
/* numeric statistics by name: vocab, synapses, assoc, facts, episodes,
 * clusters, grams, ticks, predacc, novelty, observations, experiments */
double mimic_stat(Mimic *m, const char *name);

#ifdef __cplusplus
}
#endif
#endif
