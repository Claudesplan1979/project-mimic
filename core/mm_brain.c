/*
 * MM_BRAIN.C -- the virtual analog brain.
 *
 * WHAT IT MODELS (see docs/ARCHITECTURE.md section 3 for the circuit):
 *   Each concept neuron is the software counterpart of one op-amp leaky
 *   integrator (R-C time constant TAU) feeding a comparator with a soft knee:
 *
 *       dV/dt = ( -V + I_ext*hab + SUM_j w_ij*out_j + noise ) / TAU
 *       out   = clamp( (V - THETA) * GAIN, 0, 1 )
 *
 *   - Synapses  w_ij in [0,1]: the analog of an adjustable conductance
 *     (a memristor or a digitally switched resistor ladder).
 *   - Plasticity: Hebbian, dw = eta * a_i * a_j * (1 - w).
 *   - Habituation: hab multiplies the external input; it drops by hab_rate
 *     on every stimulation and recovers toward 1 with time.
 *   - Noise: a xorshift generator stands in for a zener noise source.
 *   - Short-term memory: residual integrator charge, halved every turn.
 *
 *   ALL DATA PRODUCED HERE IS SIMULATED. No hardware is attached. The
 *   constants below are design targets, not measurements of a real circuit.
 *
 * INPUTS : word ids from the sensory layer, stimulus amplitude
 * OUTPUTS: neuron activations (spreading activation), novelty estimate
 * MEMORY : ~64 bytes per neuron + 12 bytes per synapse (+ map overhead)
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "mm_internal.h"

#define TAU_STEP 0.25f       /* dt / (R*C)                               */
#define THETA    0.35f       /* comparator threshold                     */
#define GAIN     2.5f        /* comparator slope                         */
#define VMAX     1.5f        /* supply rail (normalised)                 */
#define VMIN    -1.0f
#define MAX_ACTIVE 4000

static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float fire(float V) { return clampf((V - THETA) * GAIN, 0.0f, 1.0f); }

void br_init(Brain *b)
{
    memset(b, 0, sizeof *b);
    hm_init(&b->wordmap); hm_init(&b->synmap);
    b->rng = 12345u;
    br_word(b, "<s>", 1);                  /* id 0: sentence boundary */
    br_word(b, "<p>", 1);                  /* id 1: passage start     */
}

void br_free(Brain *b)
{
    int i;
    for (i = 0; i < b->nn; i++) { free(b->n[i].s); free(b->n[i].syn); }
    free(b->n); free(b->syn); free(b->active);
    hm_free(&b->wordmap); hm_free(&b->synmap);
    memset(b, 0, sizeof *b);
}

int br_word(Brain *b, const char *w, int create)
{
    uint64_t key = mm_hash(w);
    for (;;) {
        int id = hm_get(&b->wordmap, key);
        if (id < 0) break;
        if (!strcmp(b->n[id].s, w)) return id;
        key = key * 31u + 7u;               /* collision: probe next key */
    }
    if (!create) return -1;
    b->n = mm_grow(b->n, &b->capn, b->nn + 1, sizeof(Neuron));
    memset(&b->n[b->nn], 0, sizeof(Neuron));
    b->n[b->nn].s = mm_strdup(w);
    b->n[b->nn].hab = 1.0f;
    hm_put(&b->wordmap, key, b->nn);
    return b->nn++;
}

static uint64_t synkey(int a, int c)
{
    if (a > c) { int t = a; a = c; c = t; }
    return ((uint64_t)(uint32_t)a << 32) | (uint32_t)c;
}

static void adj_add(Neuron *n, int s)
{
    n->syn = mm_grow(n->syn, &n->capsyn, n->nsyn + 1, sizeof(int));
    n->syn[n->nsyn++] = s;
}

int br_syn(Brain *b, int a, int c, int create)
{
    int s = hm_get(&b->synmap, synkey(a, c));
    if (s >= 0 || !create) return s;
    b->syn = mm_grow(b->syn, &b->caps, b->ns + 1, sizeof(Synapse));
    b->syn[b->ns].a = a; b->syn[b->ns].b = c; b->syn[b->ns].w = 0;
    hm_put(&b->synmap, synkey(a, c), b->ns);
    adj_add(&b->n[a], b->ns); adj_add(&b->n[c], b->ns);
    return b->ns++;
}

/* Co-activation within one observation strengthens the connection. */
void br_hebb(Mimic *m, const int *ids, int n)
{
    int i, j;
    float eta = (float)m->p.eta_hebb;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n && j < i + 8; j++) {
            int s;
            if (ids[i] == ids[j] || ids[i] <= MM_PAR || ids[j] <= MM_PAR) continue;
            s = br_syn(&m->br, ids[i], ids[j], 1);
            m->br.syn[s].w += eta * (1.0f - m->br.syn[s].w);
        }
}

static void recover(Mimic *m, Neuron *n)
{
    uint32_t dt = m->tick - n->last;
    double keep = pow(1.0 - m->p.hab_recover, (double)dt);
    n->hab = (float)(1.0 - (1.0 - n->hab) * keep);
}

/* Present a stimulus and let activity spread through the network.
 * Returns the novelty of the stimulus (0 = thoroughly familiar). */
double br_stimulate(Mimic *m, const int *ids, int n, double amp, int steps)
{
    Brain *b = &m->br;
    char *mark = calloc((size_t)b->nn + 1, 1);
    float *ext = calloc((size_t)MAX_ACTIVE, sizeof(float));
    float *nv  = calloc((size_t)MAX_ACTIVE, sizeof(float));
    int i, k, st, na = 0;
    double nov = 0; int ncount = 0;

    if (!b->active) b->active = calloc(MAX_ACTIVE, sizeof(int));
    /* residual charge from the previous turn decays: short-term memory */
    for (i = 0; i < b->nactive; i++) {
        Neuron *q = &b->n[b->active[i]];
        q->V *= 0.5f; q->out = fire(q->V);
        if (q->V > 0.02f && na < MAX_ACTIVE) { b->active[na++] = b->active[i]; mark[b->active[i]] = 1; }
        else { q->V = 0; q->out = 0; }
    }
    for (i = 0; i < n; i++) {
        Neuron *q; int id = ids[i];
        if (id <= 0 || id >= b->nn) continue;
        q = &b->n[id];
        recover(m, q);
        nov += q->hab * (1.0 / (1.0 + log(1.0 + q->count)));
        ncount++;
        if (!mark[id] && na < MAX_ACTIVE) { mark[id] = 1; b->active[na++] = id; }
    }
    for (k = 0; k < na; k++) ext[k] = 0;
    for (k = 0; k < na; k++) {
        int id = b->active[k];
        for (i = 0; i < n; i++) if (ids[i] == id) { ext[k] = (float)amp * b->n[id].hab; break; }
    }
    for (st = 0; st < steps; st++) {
        int na0 = na;
        for (k = 0; k < na0; k++) {
            Neuron *q = &b->n[b->active[k]];
            float I = ext[k];
            for (i = 0; i < q->nsyn; i++) {
                Synapse *s = &b->syn[q->syn[i]];
                int o = s->a == b->active[k] ? s->b : s->a;
                I += s->w * b->n[o].out;
            }
            I += (float)(m->p.noise * (mm_frand(&b->rng) - 0.5));
            nv[k] = clampf(q->V + TAU_STEP * (-q->V + I), VMIN, VMAX);
        }
        for (k = 0; k < na0; k++) {
            Neuron *q = &b->n[b->active[k]];
            q->V = nv[k]; q->out = fire(q->V);
            if (q->out > 0.05f)                  /* recruit neighbours */
                for (i = 0; i < q->nsyn && na < MAX_ACTIVE; i++) {
                    Synapse *s = &b->syn[q->syn[i]];
                    int o = s->a == b->active[k] ? s->b : s->a;
                    if (!mark[o] && s->w > 0.05f) { mark[o] = 1; ext[na] = 0; b->active[na++] = o; }
                }
        }
    }
    /* habituate the externally driven neurons */
    for (i = 0; i < n; i++) {
        int id = ids[i];
        if (id <= 0 || id >= b->nn) continue;
        b->n[id].hab *= (float)(1.0 - m->p.hab_rate);
        b->n[id].last = m->tick;
    }
    b->nactive = na;
    free(mark); free(ext); free(nv);
    b->last_novelty = ncount ? nov / ncount : 1.0;
    return b->last_novelty;
}

void br_reset_habituation(Brain *b)
{
    int i;
    for (i = 0; i < b->nn; i++) { b->n[i].hab = 1.0f; b->n[i].V = 0; b->n[i].out = 0; }
    b->nactive = 0;
}

/* Synaptic decay and pruning during consolidation ("sleep"). */
void br_decay(Mimic *m, int *pruned)
{
    Brain *b = &m->br;
    int i, w = 0;
    for (i = 0; i < b->ns; i++) {
        b->syn[i].w *= (float)(1.0 - m->p.syn_decay);
        if (b->syn[i].w >= 0.02f) b->syn[w++] = b->syn[i];
    }
    *pruned = b->ns - w;
    b->ns = w;
    hm_free(&b->synmap);
    for (i = 0; i < b->nn; i++) b->n[i].nsyn = 0;
    for (i = 0; i < b->ns; i++) {
        hm_put(&b->synmap, synkey(b->syn[i].a, b->syn[i].b), i);
        adj_add(&b->n[b->syn[i].a], i); adj_add(&b->n[b->syn[i].b], i);
    }
}

int br_neighbors(Brain *b, int id, int *out, float *w, int max)
{
    int i, j, n = 0;
    if (id < 0 || id >= b->nn) return 0;
    for (i = 0; i < b->n[id].nsyn; i++) {
        Synapse *s = &b->syn[b->n[id].syn[i]];
        int o = s->a == id ? s->b : s->a;
        float ww = s->w;
        if (n < max) { out[n] = o; w[n] = ww; n++; }
        else if (ww > w[n - 1]) { out[n - 1] = o; w[n - 1] = ww; }
        else continue;
        for (j = n - 1; j > 0 && w[j] > w[j - 1]; j--) {     /* keep sorted */
            float tw = w[j]; int to = out[j];
            w[j] = w[j - 1]; out[j] = out[j - 1]; w[j - 1] = tw; out[j - 1] = to;
        }
    }
    return n;
}

/* ASCII oscilloscope: drive one neuron for 12 steps, release it for 12,
 * and show it and its four strongest partners. Non-destructive: runs on a
 * private copy of the five neurons. */
int br_trace(Mimic *m, int id, char *out, int len)
{
    static const char *LV = " .:-=+*#%@";
    int nb[5], i, j, st, pos = 0, n;
    float w[5], V[5] = {0}, o[5] = {0}, nvv[5], hist[5][24];
    nb[0] = id;
    n = 1 + br_neighbors(&m->br, id, nb + 1, w + 1, 4);
    for (st = 0; st < 24; st++) {
        for (i = 0; i < n; i++) {
            float I = (i == 0 && st < 12) ? 1.0f : 0.0f;
            for (j = 0; j < n; j++) if (j != i) {
                int s = br_syn(&m->br, nb[i], nb[j], 0);
                if (s >= 0) I += m->br.syn[s].w * o[j];
            }
            nvv[i] = clampf(V[i] + TAU_STEP * (-V[i] + I), VMIN, VMAX);
        }
        for (i = 0; i < n; i++) { V[i] = nvv[i]; o[i] = fire(V[i]); hist[i][st] = o[i]; }
    }
    pos = mm_appendf(out, len, pos, "SIMULATED TRACE  (stimulus on steps 0-11, off 12-23)\n");
    pos = mm_appendf(out, len, pos, "%-14s |%-24s| peak\n", "NEURON", "0         1         2   ");
    for (i = 0; i < n; i++) {
        char row[25]; float pk = 0;
        for (st = 0; st < 24; st++) {
            int lv = (int)(hist[i][st] * 9.0f + 0.5f);
            row[st] = LV[lv < 0 ? 0 : lv > 9 ? 9 : lv];
            if (hist[i][st] > pk) pk = hist[i][st];
        }
        row[24] = 0;
        pos = mm_appendf(out, len, pos, "%-14.14s |%s| %.2f%s\n", m->br.n[nb[i]].s, row, pk,
                         i ? "" : "  <- driven");
    }
    return pos;
}

/* ===================================================================== */
/*  THE LABORATORY NETWORK                                               */
/*  A separate 16-neuron bench network using the same neuron equations,   */
/*  so experiments never disturb what the mind has learned.              */
/* ===================================================================== */
#define LN 16
typedef struct { int n; float V[LN], o[LN], hab[LN], w[LN][LN]; uint32_t rng; } Lab;

static void lab_init(Lab *L, int n, uint32_t seed)
{
    memset(L, 0, sizeof *L); L->n = n; L->rng = seed;
    { int i; for (i = 0; i < LN; i++) L->hab[i] = 1.0f; }
}

/* one integration step; ext[] = external drive (before habituation) */
static void lab_step(Lab *L, const float *ext, double noise)
{
    float nv[LN]; int i, j;
    for (i = 0; i < L->n; i++) {
        float I = ext[i] * L->hab[i];
        for (j = 0; j < L->n; j++) I += L->w[j][i] * L->o[j];
        I += (float)(noise * (mm_frand(&L->rng) - 0.5));
        nv[i] = clampf(L->V[i] + TAU_STEP * (-L->V[i] + I), VMIN, VMAX);
    }
    for (i = 0; i < L->n; i++) { L->V[i] = nv[i]; L->o[i] = fire(nv[i]); }
}

static void lab_rest(Lab *L, int steps, double noise)
{
    float z[LN] = {0}; int i;
    for (i = 0; i < steps; i++) lab_step(L, z, noise);
}

/* drive neurons in `mask` for `steps`; returns peak output of neuron `watch` */
static float lab_pulse(Lab *L, unsigned mask, float amp, int steps, int watch, double noise)
{
    float e[LN] = {0}, pk = 0; int i;
    for (i = 0; i < L->n; i++) if (mask & (1u << i)) e[i] = amp;
    for (i = 0; i < steps; i++) { lab_step(L, e, noise); if (L->o[watch] > pk) pk = L->o[watch]; }
    return pk;
}

int br_experiment(Mimic *m, const char *kind, int trials, FILE *log, char *out, int len)
{
    Lab L; int t, pos = 0; double noise = m->p.noise;
    if (trials < 1) trials = 1;
    if (trials > 5000) trials = 5000;
    if (log) fprintf(log, "# PROJECT MIMIC BENCH LOG -- DATA SOURCE: SIMULATION (no hardware attached)\n"
                          "# experiment=%s trials=%d tick=%u noise=%.3f eta=%.3f hab_rate=%.3f\n",
                     kind, trials, m->tick, noise, m->p.eta_hebb, m->p.hab_rate);
    pos = mm_appendf(out, len, pos, "EXPERIMENT: %s   TRIALS: %d   SOURCE: SIMULATION\n", kind, trials);

    if (!strcmp(kind, "habituation")) {
        float first = 0, last = 0, novel, rec;
        lab_init(&L, 2, 777u + m->tick);
        if (log) fprintf(log, "trial,stimulus,amplitude,peak_response,hab_gain\n");
        for (t = 0; t < trials; t++) {
            float pk = lab_pulse(&L, 1u, 1.0f, 10, 0, noise);
            L.hab[0] *= (float)(1.0 - m->p.hab_rate);
            lab_rest(&L, 10, noise);
            L.hab[0] += (float)((1.0f - L.hab[0]) * m->p.hab_recover);
            if (!t) first = pk;
            last = pk;
            if (log) fprintf(log, "%d,repeated_tone,1.00,%.4f,%.4f\n", t + 1, pk, L.hab[0]);
        }
        novel = lab_pulse(&L, 2u, 1.0f, 10, 1, noise);
        lab_rest(&L, 10, noise);
        for (t = 0; t < 200; t++) L.hab[0] += (float)((1.0f - L.hab[0]) * m->p.hab_recover);
        rec = lab_pulse(&L, 1u, 1.0f, 10, 0, noise);
        if (log) fprintf(log, "%d,novel_tone,1.00,%.4f,1.0000\n%d,repeated_tone_after_rest,1.00,%.4f,%.4f\n",
                         trials + 1, novel, trials + 2, rec, L.hab[0]);
        pos = mm_appendf(out, len, pos,
            "  first response %.3f   last response %.3f   decrement %.1f%%\n"
            "  novel stimulus %.3f   after 200-tick rest %.3f\n"
            "  RESULT: %s\n", first, last, first > 0 ? 100.0 * (first - last) / first : 0.0, novel, rec,
            (last < 0.7f * first && novel > 0.9f * first) ? "HABITUATION OBSERVED (response fell, novel stimulus unaffected)"
                                                          : "NO CLEAR HABITUATION at these settings");
    } else if (!strcmp(kind, "conditioning")) {
        /* 0 TONE (to be conditioned) 1 FOOD (unconditioned) 2 RESPONSE 3 LIGHT (control) */
        float pre, post, ctrl, w0;
        lab_init(&L, 4, 999u + m->tick);
        L.w[1][2] = 1.2f; L.w[0][2] = 0.05f; L.w[3][2] = 0.05f;
        w0 = L.w[0][2];
        pre = lab_pulse(&L, 1u, 1.0f, 12, 2, noise); lab_rest(&L, 20, noise);
        if (log) fprintf(log, "trial,stimulus,amplitude,response_peak,w_tone_response,dw\n"
                              "0,tone_alone_pretest,1.00,%.4f,%.4f,0\n", pre, L.w[0][2]);
        for (t = 0; t < trials; t++) {
            float e[LN] = {0}, pk = 0, before = L.w[0][2]; int s;
            e[0] = 1.0f; e[1] = 1.0f;
            for (s = 0; s < 12; s++) {
                lab_step(&L, e, noise);
                if (L.o[2] > pk) pk = L.o[2];
                L.w[0][2] += (float)(m->p.eta_hebb * 0.2 * L.o[0] * L.o[2] * (1.5f - L.w[0][2]));
            }
            lab_rest(&L, 20, noise);
            if (log) fprintf(log, "%d,tone+food,1.00,%.4f,%.4f,%.5f\n", t + 1, pk, L.w[0][2], L.w[0][2] - before);
        }
        post = lab_pulse(&L, 1u, 1.0f, 12, 2, noise); lab_rest(&L, 20, noise);
        ctrl = lab_pulse(&L, 8u, 1.0f, 12, 2, noise);
        if (log) fprintf(log, "%d,tone_alone_posttest,1.00,%.4f,%.4f,0\n%d,light_alone_control,1.00,%.4f,%.4f,0\n",
                         trials + 1, post, L.w[0][2], trials + 2, ctrl, L.w[3][2]);
        pos = mm_appendf(out, len, pos,
            "  tone alone BEFORE pairing: %.3f   AFTER %d pairings: %.3f\n"
            "  tone->response weight %.3f -> %.3f   unpaired light (control): %.3f\n"
            "  RESULT: %s\n", pre, trials, post, w0, L.w[0][2], ctrl,
            (post > pre + 0.2f && ctrl < 0.2f) ? "ASSOCIATION FORMED (and specific to the paired stimulus)"
                                               : "NO RELIABLE ASSOCIATION at these settings");
    } else if (!strcmp(kind, "propagation")) {
        double lat[8] = {0}; int reach[8] = {0}, i;
        if (log) fprintf(log, "trial,stage,first_step_above_0.1\n");
        for (t = 0; t < trials; t++) {
            float e[LN] = {0}; int first[8], s;
            lab_init(&L, 8, 31u * (uint32_t)t + 5u + m->tick);
            for (i = 0; i < 7; i++) L.w[i][i + 1] = 0.9f;
            for (i = 0; i < 8; i++) first[i] = -1;
            e[0] = 1.0f;
            for (s = 0; s < 80; s++) {
                lab_step(&L, e, noise);
                for (i = 0; i < 8; i++) if (first[i] < 0 && L.o[i] > 0.1f) first[i] = s;
            }
            for (i = 0; i < 8; i++) {
                if (log) fprintf(log, "%d,%d,%d\n", t + 1, i, first[i]);
                if (first[i] >= 0) { reach[i]++; lat[i] += first[i]; }
            }
        }
        pos = mm_appendf(out, len, pos, "  stage  reached  mean latency (steps)\n");
        for (i = 0; i < 8; i++)
            pos = mm_appendf(out, len, pos, "  %5d  %6.1f%%  %8.2f\n", i, 100.0 * reach[i] / trials,
                             reach[i] ? lat[i] / reach[i] : -1.0);
        pos = mm_appendf(out, len, pos, "  RESULT: signal %s the end of the chain; delay accumulates per stage\n",
                         reach[7] ? "reaches" : "does NOT reach");
    } else if (!strcmp(kind, "variability")) {
        double sum = 0, sq = 0; int sustained = 0;
        if (log) fprintf(log, "trial,seed,total_response_during,total_activity_after_release\n");
        for (t = 0; t < trials; t++) {
            uint32_t seed = 1000u + (uint32_t)t * 7919u;
            int i, j; float during = 0, after = 0;
            lab_init(&L, 6, seed);
            for (i = 0; i < 6; i++) for (j = 0; j < 6; j++)
                if (i != j) L.w[i][j] = (float)(mm_frand(&L.rng) * 0.6);
            lab_pulse(&L, 1u, 1.0f, 15, 0, noise);
            for (i = 0; i < 6; i++) during += L.o[i];
            lab_rest(&L, 30, noise);
            for (i = 0; i < 6; i++) after += L.o[i];
            sum += during; sq += during * during;
            if (after > 0.5f) sustained++;
            if (log) fprintf(log, "%d,%u,%.4f,%.4f\n", t + 1, seed, during, after);
        }
        {
            double mean = sum / trials, sd = sqrt(fabs(sq / trials - mean * mean));
            pos = mm_appendf(out, len, pos,
                "  random-weight networks: mean response %.3f  sd %.3f\n"
                "  reverberation (activity persists 30 steps after release): %d of %d (%.1f%%)\n"
                "  RESULT: outcome depends strongly on initial wiring; recurrent loops can hold activity\n",
                mean, sd, sustained, trials, 100.0 * sustained / trials);
        }
    } else {
        pos = mm_appendf(out, len, pos, "  unknown experiment. kinds: habituation conditioning propagation variability\n");
        return -pos;
    }
    return pos;
}
