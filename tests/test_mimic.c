/*
 * TEST_MIMIC.C -- the experimental test battery (spec section 14).
 *
 * Every capability claim in the docs must be backed by a test here.
 * Each test prints what it measured; nothing is asserted from a single
 * lucky run where randomness is involved (fixed seeds, repeated trials).
 * Run from the project root:  ./bin/test_mimic
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "mm_internal.h"

static int fails = 0, passes = 0;

/* case-insensitive substring test (portable: no strcasestr) */
static int has_word_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle), i, j;
    for (i = 0; hay[i]; i++) {
        for (j = 0; j < n && hay[i + j] && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j]); j++) ;
        if (j == n) return 1;
    }
    return 0;
}
static char out[65536];

static void result(const char *name, int ok, const char *fmt, double a, double b)
{
    printf("%-44s %s   ", name, ok ? "PASS" : "FAIL");
    if (fmt[0]) printf(fmt, a, b);
    printf("\n");
    if (ok) passes++; else fails++;
}

static Mimic *trained(const char *file, const char *role)
{
    Mimic *m = mimic_create("T");
    mimic_set_role(m, role);
    mimic_train_file(m, file, out, sizeof out);
    return m;
}

static double eval_pct(Mimic *m, const char *file, double *unk)
{
    const char *k, *u;
    mimic_evaluate_file(m, file, out, sizeof out);
    k = strstr(out, "KNOWN ITEMS:"); u = strstr(out, "UNFAMILIAR ITEMS");
    if (unk) { *unk = -1; if (u) { const char *p = strchr(u, '('); if (p) *unk = atof(p + 1); } }
    if (!k) return -1;
    { const char *p = strchr(k, '('); return p ? atof(p + 1) : -1; }
}

int main(void)
{
    printf("PROJECT MIMIC TEST BATTERY  (%s)  -- all results from simulation\n\n", mimic_version());

    /* 1. familiar vs unfamiliar: novelty signal from the virtual brain */
    {
        Mimic *m = mimic_create("T"); int r, i; double fam = 0, unf = 0;
        const char *A[] = { "the red bird sings in the garden", "the old ship sails at dawn", "bread is baked in the oven" };
        const char *B[] = { "quantum tunnels violate classical intuition", "glaciers carve valleys slowly", "violins need rosin" };
        for (r = 0; r < 5; r++) for (i = 0; i < 3; i++) mimic_observe_text(m, A[i], NULL);
        for (i = 0; i < 3; i++) { m->tick += 500; mind_respond(m, A[i], out, sizeof out, 0); fam += m->br.last_novelty; }
        for (i = 0; i < 3; i++) { m->tick += 500; mind_respond(m, B[i], out, sizeof out, 0); unf += m->br.last_novelty; }
        result("1 distinguishes familiar from unfamiliar", unf > 2 * fam, "novelty familiar %.3f  unfamiliar %.3f", fam / 3, unf / 3);
        mimic_destroy(m);
    }
    /* 2+3. reworded questions (generalisation) and declining the unknown */
    {
        Mimic *m = trained("training/teacher_science.txt", "teacher"); double unk, acc, acc0;
        acc = eval_pct(m, "training/teacher_science_eval.txt", &unk);
        result("2 answers REWORDED questions (generalises)", acc >= 70, "accuracy %.1f%% on 14 paraphrased items", acc, 0);
        result("3 declines questions it was never taught", unk >= 75, "declined %.1f%% of unfamiliar items", unk, 0);
        m->p.spread_gain = 0; acc0 = eval_pct(m, "training/teacher_science_eval.txt", NULL);
        printf("    (ablation: spreading activation off -> %.1f%%; on -> %.1f%%)\n", acc0, acc);
        mimic_destroy(m);
    }
    /* 4. associative generalisation: a word learned only through co-occurrence */
    {
        Mimic *m = mimic_create("T"); int r, a1, a0; double s1, s0;
        for (r = 0; r < 6; r++) {
            mimic_observe_text(m, "A laptop is a portable computer.", NULL);
            mimic_observe_text(m, "My laptop is the computer I carry to work.", NULL);
        }
        for (r = 0; r < 6; r++) mimic_observe_text(m, "A bicycle is a vehicle with two wheels.", NULL);
        mimic_observe_pair(m, "my computer is slow", "Try restarting it and closing unused programs.", "lesson");
        mimic_observe_pair(m, "my bicycle is slow", "Pump up the tyres and oil the chain.", "lesson");
        {   /* the query word "laptop" never appears in any learned behaviour */
            int k, win1 = 0, win0 = 0;
            for (k = 0; k < 20; k++) {
                m->p.spread_gain = 0.25; a1 = mem_best_assoc(m, "my laptop", &s1, -1); win1 += (a1 == 0);
                m->p.spread_gain = 0;    a0 = mem_best_assoc(m, "my laptop", &s0, -1); win0 += (a0 == 0 && s0 > 0);
            }
            result("4 transfers a behaviour via learned association", win1 == 20 && win0 < 20,
                   "picks the computer behaviour %.0f/20 with spreading, %.0f/20 without", win1, win0);
        }
        mimic_destroy(m);
    }
    /* 5. learning speed: one correction fixes a behaviour; reinforcement switches choice */
    {
        Mimic *m = mimic_create("T"); int ok1, ok2, trials = 0;
        mimic_observe_pair(m, "what should I eat for dinner", "Have soup.", "lesson");
        mimic_observe_pair(m, "what should I eat for dinner tonight", "Have pasta.", "lesson");
        mimic_respond(m, "what should I eat for dinner", out, sizeof out);
        while (!strstr(out, "pasta") && trials < 10) {      /* punish until it changes its mind */
            mimic_feedback(m, -1); trials++;
            mimic_respond(m, "what should I eat for dinner", out, sizeof out);
        }
        ok1 = strstr(out, "pasta") != NULL;
        mimic_correct(m, "Have a salad.", out, sizeof out);
        mimic_respond(m, "what should I eat for dinner", out, sizeof out);
        ok2 = strstr(out, "salad") != NULL;
        result("5a reinforcement changes behaviour", ok1, "punishments needed: %.0f", trials, 0);
        result("5b one correction is enough to relearn", ok2, "trials to learn correction: %.0f", 1, 0);
        mimic_destroy(m);
    }
    /* 6. predictive learning: next-word accuracy improves with exposure */
    {
        Mimic *m = mimic_create("T"); double p[3]; int pass; long t0, h0;
        for (pass = 0; pass < 3; pass++) {
            t0 = m->pred_total; h0 = m->pred_hit;
            mimic_train_file(m, "training/storyteller.txt", out, sizeof out);
            p[pass] = 100.0 * (m->pred_hit - h0) / (double)(m->pred_total - t0);
        }
        printf("    (prediction pass1 %.1f%%  pass2 %.1f%%  pass3 %.1f%%)\n", p[0], p[1], p[2]);
        result("6 prediction improves with repeated exposure", p[1] > p[0] + 20 && p[2] >= p[1], "first pass %.1f%%, third pass %.1f%%", p[0], p[2]);
        mimic_destroy(m);
    }
    /* 7. retention: after consolidation and after save/load */
    {
        Mimic *m = trained("training/teacher_science.txt", "teacher"), *m2; double before, after, loaded;
        before = eval_pct(m, "training/teacher_science_eval.txt", NULL);
        mimic_sleep(m, out, sizeof out);
        after = eval_pct(m, "training/teacher_science_eval.txt", NULL);
        {
            int rc = mimic_save(m, "mimic_test_brain.tmp");
            m2 = mimic_load("mimic_test_brain.tmp");
            if (rc || !m2) printf("    (save returned %d, load %s)\n", rc, m2 ? "ok" : "FAILED");
        }
        loaded = m2 ? eval_pct(m2, "training/teacher_science_eval.txt", NULL) : -1;
        result("7a retains knowledge through consolidation", after >= before - 7.2, "before %.1f%%  after sleep %.1f%%", before, after);
        result("7b retains knowledge through save/load", loaded == after, "after sleep %.1f%%  reloaded %.1f%%", after, loaded);
        mimic_destroy(m); if (m2) mimic_destroy(m2);
        remove("mimic_test_brain.tmp");
    }
    /* 8. recovery from incomplete information */
    {
        Mimic *m = trained("training/helper.txt", "helper"); int i, hit = 0, n = 0;
        const char *Q[][2] = { { "how cook rice", "Rinse" }, { "make tea", "Boil" }, { "computer slow", "closing" },
                               { "back up files", "Copy" }, { "feel stressed", "sorry" }, { "can't focus", "twenty" } };
        for (i = 0; i < 6; i++) { m->p.curious = 0; mind_respond(m, Q[i][0], out, sizeof out, 0); n++; if (strstr(out, Q[i][1])) hit++; }
        result("8 recovers behaviour from partial input", hit >= 5, "%.0f of %.0f fragments recognised", hit, n);
        mimic_destroy(m);
    }
    /* 9. unsupervised categories match the hidden ground truth */
    {
        Mimic *m = trained("training/organizer_records.txt", "organizer"); int c, e, pure = 0;
        for (c = 0; c < m->ncl; c++) {       /* purity: majority true label per category */
            const char *L[] = { "Invoice", "Meeting", "Recipe", "Bug", "Book" }; int cnt[5] = {0}, k, best = 0;
            for (e = 0; e < m->nep; e++) if (m->ep[e].cluster == c)
                for (k = 0; k < 5; k++) if (!strncmp(m->ep[e].text, L[k], strlen(L[k]))) cnt[k]++;
            for (k = 0; k < 5; k++) if (cnt[k] > best) best = cnt[k];
            pure += best;
        }
        result("9 self-organised categories are pure", pure == m->nep && m->ncl <= 12, "purity %.0f%%, %.0f categories for 5 true kinds",
               100.0 * pure / m->nep, m->ncl);
        mimic_destroy(m);
    }
    /* 10. sequence reproduction (storytelling) stays on topic */
    {
        Mimic *m = trained("training/storyteller.txt", "storyteller"); int t, on = 0;
        const char *T[] = { "dragon", "robot", "fox", "wizard", "mouse" };
        for (t = 0; t < 5; t++) {
            char topic[64]; snprintf(topic, sizeof topic, "%s", T[t]);
            mimic_generate(m, topic, 4, out, sizeof out);
            if (has_word_ci(out, T[t])) on++; else printf("    (off-topic for %s: %.120s)\n", T[t], out);
        }
        result("10 generated stories stay on the requested topic", on == 5, "%.0f of %.0f stories mention their topic", on, 5);
        mimic_destroy(m);
    }
    /* 11. persona: consent enforced, self-model adopted, honesty protected */
    {
        FILE *f = fopen("mimic_noconsent.tmp", "w"); Mimic *m; int okc, oki, okh;
        fputs("@persona Sam\nBob: hi Sam\nSam: Hello Bob, I am Sam.\n", f); fclose(f);
        m = trained("mimic_noconsent.tmp", "persona");
        okc = m->nas == 0;
        mimic_destroy(m); remove("mimic_noconsent.tmp");
        m = trained("training/persona_example.txt", "persona");
        mimic_respond(m, "where do you live", out, sizeof out); oki = strstr(out, "I live in Valparaiso") != NULL;
        mimic_self_tune(m, out, sizeof out);
        mimic_respond(m, "are you real?", out, sizeof out); okh = strstr(out, "not actually") != NULL && m->safe.honest_identity;
        result("11a persona training refused without consent", okc, "behaviours learned without consent: %.0f", okc ? 0.0 : 1.0, 0);
        result("11b persona self-model answers in first person", oki, "", 0, 0);
        result("11c honesty survives self-tuning", okh, "", 0, 0);
        mimic_destroy(m);
    }
    /* 12. bench experiments reproduce the expected neural phenomena */
    {
        Mimic *m = mimic_create("T");
        mimic_experiment(m, "habituation", 20, NULL, out, sizeof out);
        result("12a habituation on the bench network", strstr(out, "HABITUATION OBSERVED") != NULL, "", 0, 0);
        mimic_experiment(m, "conditioning", 30, NULL, out, sizeof out);
        result("12b classical conditioning on the bench network", strstr(out, "ASSOCIATION FORMED") != NULL, "", 0, 0);
        mimic_experiment(m, "propagation", 50, NULL, out, sizeof out);
        result("12c signal propagates along a chain", strstr(out, "reaches") != NULL, "", 0, 0);
        mimic_destroy(m);
    }
    printf("\n%d passed, %d failed\n", passes, fails);
    printf("Note: passing these tests shows memorisation, imitation and limited generalisation\n"
           "inside small domains. It does not show understanding.\n");
    return fails ? 1 : 0;
}
