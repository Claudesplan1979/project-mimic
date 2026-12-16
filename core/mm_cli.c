/*
 * MM_CLI.C -- "mimic", the plain C console front end.
 *
 * The Pascal hub (hub/mimichub.pas) is the full control panel. This program
 * is the minimal teletype interface for scripting, testing and machines
 * without a Pascal compiler.
 *
 *   mimic new    <brain> [identity] [role]
 *   mimic train  <brain> <file>...
 *   mimic chat   <brain>
 *   mimic ask    <brain> <text...>
 *   mimic story  <brain> [topic...]
 *   mimic eval   <brain> <file>
 *   mimic sleep  <brain>
 *   mimic tune   <brain>
 *   mimic exp    <brain> <habituation|conditioning|propagation|variability> <trials> [log.csv]
 *   mimic report <brain> <what...>
 *   mimic cmd    <brain> <command...>
 *   mimic role   <brain> <role> [identity]
 *   mimic consent <brain> <statement...>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mimic.h"

#define BUF 65536
static char out[BUF];

static void join(int argc, char **argv, int from, char *dst, int len)
{
    int i; dst[0] = 0;
    for (i = from; i < argc; i++) {
        if (i > from) strncat(dst, " ", (size_t)len - strlen(dst) - 1);
        strncat(dst, argv[i], (size_t)len - strlen(dst) - 1);
    }
}

static int save(Mimic *m, const char *path)
{
    char bak[1024];
    snprintf(bak, sizeof bak, "%s.bak", path);
    remove(bak);                            /* (Windows rename will not replace) */
    rename(path, bak);                      /* keep one previous version */
    if (mimic_save(m, path)) { fprintf(stderr, "save failed: %s\n", path); return 1; }
    return 0;
}

static void chat(Mimic *m, const char *path)
{
    char line[4096];
    mimic_status_line(m, out, BUF);
    printf("%s\n", out);
    printf("Talk to MIMIC. /good /bad  /fix <better answer>  /report <what>  /sleep  /save  /quit\n");
    for (;;) {
        printf("YOU> "); fflush(stdout);
        if (!fgets(line, sizeof line, stdin)) break;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        if (!strcmp(line, "/quit") || !strcmp(line, "/q")) break;
        if (!strcmp(line, "/good")) { mimic_feedback(m, 1); puts("  (reinforced)"); continue; }
        if (!strcmp(line, "/bad")) { mimic_feedback(m, -1); puts("  (punished -- use /fix <answer> to teach the right one)"); continue; }
        if (!strncmp(line, "/fix ", 5)) { mimic_correct(m, line + 5, out, BUF); printf("  %s\n", out); continue; }
        if (!strncmp(line, "/report ", 8)) { mimic_report(m, line + 8, out, BUF); fputs(out, stdout); continue; }
        if (!strcmp(line, "/sleep")) { mimic_sleep(m, out, BUF); fputs(out, stdout); continue; }
        if (!strcmp(line, "/save")) { if (!save(m, path)) puts("  saved"); continue; }
        mimic_respond(m, line, out, BUF);
        printf("MIMIC> %s\n", out);
    }
    save(m, path);
}

int main(int argc, char **argv)
{
    Mimic *m; const char *cmd, *path; char text[8192]; int dirty = 1, rc = 0;
    if (argc < 3) {
        fprintf(stderr, "%s\nusage: mimic new|train|chat|ask|story|eval|sleep|tune|exp|report|cmd|role|consent <brain> ...\n",
                mimic_version());
        return 1;
    }
    cmd = argv[1]; path = argv[2];
    if (!strcmp(cmd, "new")) {
        m = mimic_create(argc > 3 ? argv[3] : "MIMIC");
        if (argc > 4 && mimic_set_role(m, argv[4])) { fprintf(stderr, "unknown role %s\n", argv[4]); return 1; }
        rc = save(m, path);
        if (!rc) printf("created %s\n", path);
        mimic_destroy(m);
        return rc;
    }
    m = mimic_load(path);
    if (!m) { fprintf(stderr, "cannot load brain %s (create it with: mimic new %s)\n", path, path); return 1; }
    if (!strcmp(cmd, "train")) {
        int i;
        for (i = 3; i < argc; i++) { mimic_train_file(m, argv[i], out, BUF); fputs(out, stdout); }
    } else if (!strcmp(cmd, "chat")) { chat(m, path); dirty = 0; }
    else if (!strcmp(cmd, "ask")) { join(argc, argv, 3, text, sizeof text); mimic_respond(m, text, out, BUF); printf("%s\n", out); }
    else if (!strcmp(cmd, "story")) { join(argc, argv, 3, text, sizeof text); mimic_generate(m, text, 6, out, BUF); printf("%s\n", out); }
    else if (!strcmp(cmd, "eval")) { if (argc > 3) { mimic_evaluate_file(m, argv[3], out, BUF); fputs(out, stdout); } dirty = 0; }
    else if (!strcmp(cmd, "sleep")) { mimic_sleep(m, out, BUF); fputs(out, stdout); }
    else if (!strcmp(cmd, "tune")) { mimic_self_tune(m, out, BUF); fputs(out, stdout); }
    else if (!strcmp(cmd, "exp")) {
        if (argc < 5) { fprintf(stderr, "mimic exp <brain> <kind> <trials> [log]\n"); rc = 1; }
        else { mimic_experiment(m, argv[3], atoi(argv[4]), argc > 5 ? argv[5] : NULL, out, BUF); fputs(out, stdout); }
    } else if (!strcmp(cmd, "report")) { join(argc, argv, 3, text, sizeof text); mimic_report(m, text, out, BUF); fputs(out, stdout); dirty = 0; }
    else if (!strcmp(cmd, "cmd")) { join(argc, argv, 3, text, sizeof text); rc = mimic_command(m, text, out, BUF) < 0; printf("%s\n", out); }
    else if (!strcmp(cmd, "role")) {
        if (argc < 4 || mimic_set_role(m, argv[3])) { fprintf(stderr, "roles: storyteller teacher helper organizer persona custom\n"); rc = 1; }
        if (argc > 4) mimic_set_identity(m, argv[4]);
    } else if (!strcmp(cmd, "consent")) { join(argc, argv, 3, text, sizeof text); mimic_set_consent(m, text); }
    else { fprintf(stderr, "unknown command %s\n", cmd); rc = 1; dirty = 0; }
    if (dirty && !rc) rc = save(m, path);
    mimic_destroy(m);
    return rc;
}
