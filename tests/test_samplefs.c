/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Sample files: names split, folders listed, made and offered fresh, free names, moves that never overwrite, the
 * WAVs one folder deep, and the name pop-up's folders through sfs_pick_* */
#include "../src/samplefs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

static char root[256];
static void touch(const char *rel)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "w");
    if (f) fputs("x", f), fclose(f);
}
static int there(const char *rel)
{
    char p[512];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s", root, rel);
    return stat(p, &st) == 0;
}
static void sub(const char *rel)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    mkdir(p, 0755);
}
static void press(int b, int n) { while (n-- > 0) np_button(b); }

int main(void)
{
    char n[64], t[64], p[1200];
    snprintf(root, sizeof root, "/tmp/test_samplefs.XXXXXX");
    if (!mkdtemp(root)) { printf("FAIL no temp folder\n"); return 1; }

    /* the two halves of a name */
    sfs_split("breaks/SAMPLES2/FLIP_2BAR.wav", n, sizeof n, t, sizeof t);
    CHECK(!strcmp(n, "FLIP") && !strcmp(t, "_2BAR.wav"), "split FLIP_2BAR: %s %s", n, t);
    sfs_split("AB_t1.wav", n, sizeof n, t, sizeof t);
    CHECK(!strcmp(n, "AB") && !strcmp(t, "_t1.wav"), "split AB_t1: %s %s", n, t);
    sfs_split("FLIP.wav", n, sizeof n, t, sizeof t);
    CHECK(!strcmp(n, "FLIP") && !strcmp(t, ".wav"), "split FLIP.wav: %s %s", n, t);
    sfs_split("AMEN", n, sizeof n, t, sizeof t);
    CHECK(!strcmp(n, "AMEN") && !*t, "split a folder: %s '%s'", n, t);

    /* folders: only names, sorted; fresh ones; made with a mark */
    sub("SAMPLES1"), sub("B-SIDE"), sub("lower case"), sub(".hidden");
    touch("NOTADIR");
    char fl[8][NP_NAME_MAX + 1];
    int nf = sfs_folders(root, fl, 8);
    CHECK(nf == 2 && !strcmp(fl[0], "B-SIDE") && !strcmp(fl[1], "SAMPLES1"), "folders: %d", nf);
    sfs_fresh_folder(root, "SAMPLES", n, sizeof n);
    CHECK(!strcmp(n, "SAMPLES2"), "fresh folder: %s", n);
    CHECK(sfs_make_folder(root, "SAMPLES2", ".sampleset", "mark\n") == 0 && there("SAMPLES2/.sampleset"), "made with a mark");
    CHECK(sfs_make_folder(root, "SAMPLES2", ".sampleset", "mark\n") == 0, "made again: fine");
    CHECK(sfs_make_folder(root, "bad/name", NULL, NULL) != 0 && sfs_make_folder(root, "", NULL, NULL) != 0, "not a name: refused");
    snprintf(p, sizeof p, "%s/NEWROOT", root);
    CHECK(sfs_make_folder(p, "X", NULL, NULL) == 0, "the root made too");

    /* free names: a mix and its tracks together */
    touch("AB_mix.wav"), touch("AB-2_t1.wav");
    const char *tails[] = {"_mix.wav", "_t1.wav"};
    sfs_free_name(root, "AB", tails, 2, n, sizeof n);
    CHECK(!strcmp(n, "AB-3"), "free name: %s", n);
    sfs_free_name(root, "cd", tails, 2, n, sizeof n);
    CHECK(!strcmp(n, "CD"), "free name fitted: %s", n);

    /* moves: renamed into a folder, never over another */
    touch("REC1_2BAR.wav");
    snprintf(p, sizeof p, "%s/REC1_2BAR.wav", root);
    char dir[600], to[1200];
    snprintf(dir, sizeof dir, "%s/SAMPLES2", root);
    CHECK(sfs_move(p, dir, "FLIP", "_2BAR.wav", to, sizeof to) == 0 && there("SAMPLES2/FLIP_2BAR.wav") && !there("REC1_2BAR.wav"), "moved");
    touch("REC2_2BAR.wav");
    snprintf(p, sizeof p, "%s/REC2_2BAR.wav", root);
    CHECK(sfs_move(p, dir, "FLIP", "_2BAR.wav", NULL, 0) == EEXIST && there("REC2_2BAR.wav"), "taken: refused, left as it was");
    CHECK(sfs_move(p, dir, "bad name", "_2BAR.wav", NULL, 0) == EINVAL, "not a name: refused");
    CHECK(sfs_move(to, dir, "FLIP", "_2BAR.wav", NULL, 0) == 0, "onto itself: nothing to do");

    /* the WAVs, one folder deep */
    touch("SAMPLES1/ZED_t2.wav"), touch("SAMPLES1/._junk.wav"), touch("readme.txt");
    sub("SAMPLES1/DEEP"), touch("SAMPLES1/DEEP/X.wav");
    SfsEntry e[16];
    int ne = sfs_list_wavs(root, e, 16, SFS_BY_NAME);
    CHECK(ne == 5, "wavs: %d", ne);
    CHECK(ne == 5 && !strcmp(e[0].rel, "AB-2_t1.wav") && !strcmp(e[3].rel, "SAMPLES1/ZED_t2.wav") && !strcmp(e[4].rel, "SAMPLES2/FLIP_2BAR.wav"),
          "wavs by name: %s ... %s", e[0].rel, ne > 4 ? e[4].rel : "");
    snprintf(p, sizeof p, "%s/SAMPLES1/ZED_t2.wav", root);
    struct timespec ts[2] = {{4000000000LL, 0}, {4000000000LL, 0}};
    utimensat(AT_FDCWD, p, ts, 0);
    ne = sfs_list_wavs(root, e, 16, SFS_NEWEST);
    CHECK(ne == 5 && !strcmp(e[0].rel, "SAMPLES1/ZED_t2.wav"), "newest first: %s", e[0].rel);
    CHECK(sfs_list_wavs(root, e, 2, SFS_BY_NAME) == 2, "at most max");

    sfs_stamp_name(n, sizeof n, "take", 0);
    CHECK(!strncmp(n, "TAKE-", 5) && strlen(n) == 11, "stamp: %s", n);

    /* with the name pop-up: root first, its folders, + NEW */
    SfsPick pk;
    int np = sfs_pick_scan(&pk, root, "recordings", "SAMPLES");
    CHECK(np == 5 && !strcmp(pk.ptr[0], "RECORDINGS") && !strcmp(pk.ptr[1], "B-SIDE") && !strcmp(pk.fresh, "SAMPLES3"), "pick: %d %s", np, pk.fresh);
    CHECK(sfs_pick_find(&pk, "SAMPLES1") == 3 && sfs_pick_find(&pk, "") == 0 && sfs_pick_find(&pk, "NOPE") == -1, "pick find");
    char nm[NP_NAME_MAX + 1], fo[NP_NAME_MAX + 1];
    sfs_pick_open(&pk, "SAVE", "ab", 3);
    press(NP_START, 1);
    CHECK(sfs_pick_result(&pk, nm, sizeof nm, dir, sizeof dir, fo, sizeof fo, NULL, NULL) == 0 && !strcmp(nm, "AB") && !strcmp(fo, "SAMPLES1"), "pick a folder: %s %s", nm, fo);
    snprintf(p, sizeof p, "%s/SAMPLES1", root);
    CHECK(!strcmp(dir, p), "its path: %s", dir);
    sfs_pick_open(&pk, "SAVE", "ab", 0);
    press(NP_START, 1);
    sfs_pick_result(&pk, nm, sizeof nm, dir, sizeof dir, fo, sizeof fo, NULL, NULL);
    CHECK(!*fo && !strcmp(dir, root), "root itself: '%s' %s", fo, dir);
    sfs_pick_open(&pk, "SAVE", "ab", pk.n);
    press(NP_START, 1);
    CHECK(sfs_pick_result(&pk, nm, sizeof nm, dir, sizeof dir, fo, sizeof fo, ".sampleset", "") == 0 && !strcmp(fo, "SAMPLES3") && there("SAMPLES3/.sampleset"), "+ NEW made: %s", fo);
    np = sfs_pick_scan(&pk, root, NULL, NULL);
    CHECK(np == 5 && !strcmp(pk.ptr[0], "B-SIDE") && sfs_pick_find(&pk, "") == -1, "pick without root: %d", np);

    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) {}
    printf("%s: %d failed\n", fails ? "FAIL test_samplefs" : "ok test_samplefs", fails);
    return fails != 0;
}
