/* Day of the Viper – generator checks (no window).
 *   --gendump MAZE SEED            generate a floor, print the grid and its contents
 *   --findseed FILE.SAV MAZE SKIP  try every 15-bit seed (with 0..SKIP rand() calls before the
 *                                  generator) and score the result against a MAZE<n>.SAV/.WK file
 *                                  written by the original game (819 cells + 22 words, little endian) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "viper.h"

static int load_template(const char *datadir, int maze, Maze *m)
{
    char path[600];
    snprintf(path, sizeof path, "%s/MAZES/MAZE%d.SDW", datadir, maze);
    return maze_load(m, path);
}

static void generate(const Maze *tpl, Maze *m, Floor *f, int maze)
{
    *m = *tpl;
    gen_floor(m, f, maze);
    if (maze == 0) gen_new_game_fixup(m);
}

static char cell_char(int c)
{
    int t = c & 15;
    if (c & 0x7000) return 'R';
    if (t == 1) return '#';
    if (t == 0) return ' ';
    if (t == 3) return '0' + ((c >> 4) & 0x7F) - 0x79;      /* door colour 0..4 */
    if (t == 2) return ((c >> 4) & 0x7F) ? '*' : '.';
    return "0123456789ABCDEF"[t];                            /* rooms 4..15 */
}

static void dump(const Maze *m, const Floor *f)
{
    printf("maze %d building %d floor %d start (%d,%d) dir %d robots %d types", f->maze, f->building,
           f->floor, f->start_x, f->start_y, f->start_dir, f->robots_start);
    for (int i = 0; i < 8 && f->guard_types[i] >= 0; i++) printf(" %d", f->guard_types[i]);
    printf("\nslots:");
    for (int i = 0; i < 6; i++) printf(" [%s]", item_name(f->slots[i]));
    printf("\n");
    for (int y = 0; y < MAZE_H; y++) {
        for (int x = 0; x < MAZE_W; x++) putchar(cell_char(m->cell[y][x]));
        putchar('\n');
    }
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            int c = m->cell[y][x], code = (c >> 4) & 0x7F, t = c & 15;
            if (t != 3 && code) printf("  (%2d,%2d) type %2d item 0x%02X %s\n", x, y, t, code, item_name(code));
        }
}

static int read_sav(const char *path, uint16_t cells[MAZE_H][MAZE_W], int st[22])
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    uint8_t b[(MAZE_W * MAZE_H + 22) * 2];
    size_t n = fread(b, 1, sizeof b, fp);
    fclose(fp);
    if (n != sizeof b) return 0;
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            int i = (y * MAZE_W + x) * 2;
            cells[y][x] = (uint16_t)(b[i] | b[i + 1] << 8);
        }
    for (int k = 0; k < 22; k++) {
        int i = (MAZE_W * MAZE_H + k) * 2;
        st[k] = (int16_t)(b[i] | b[i + 1] << 8);
    }
    return 1;
}

/* score: cells whose type and content match; robots/hidden bits change during play */
static int score(const Maze *m, const Floor *f, uint16_t sav[MAZE_H][MAZE_W], const int st[22])
{
    int s = 0;
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++)
            s += (m->cell[y][x] & 0x7FF) == (sav[y][x] & 0x7FF);
    for (int i = 0; i < 6; i++) s += 4 * (f->slots[i] == st[i]);   /* words 0-5 = slots */
    return s;
}

int gentest_main(const char *datadir, int argc, char **argv)
{
    if (!exe_load(datadir)) { fprintf(stderr, "no usable VIPER.EXE/ENEMY.PE in %s\n", datadir); return 1; }
    static Maze tpl, m;
    Floor f;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--gendump") && i + 2 < argc) {
            int maze = atoi(argv[i + 1]);
            unsigned seed = (unsigned)strtoul(argv[i + 2], NULL, 0);
            if (!load_template(datadir, maze, &tpl)) { fprintf(stderr, "no template\n"); return 1; }
            ms_srand(seed);
            generate(&tpl, &m, &f, maze);
            printf("seed %u\n", seed);
            dump(&m, &f);
            return 0;
        }
        if (!strcmp(argv[i], "--findseed") && i + 3 < argc) {
            static uint16_t sav[MAZE_H][MAZE_W];
            int st[22];
            int maze = atoi(argv[i + 2]), maxskip = atoi(argv[i + 3]);
            if (!read_sav(argv[i + 1], sav, st)) { fprintf(stderr, "cannot read %s\n", argv[i + 1]); return 1; }
            if (!load_template(datadir, maze, &tpl)) { fprintf(stderr, "no template\n"); return 1; }
            printf("SAV state words:");
            for (int k = 0; k < 22; k++) printf(" %d", st[k]);
            printf("\nSAV slots:");
            for (int k = 0; k < 6; k++) printf(" [%s]", item_name(st[k]));
            printf("\n");
            int best[5] = { 0 }, bseed[5] = { 0 }, bskip[5] = { 0 };
            long tries = 0;
            for (unsigned seed = 0; seed < 32768; seed++) {
                ms_srand(seed);
                uint32_t s0 = ms_state();
                for (int k = 0; k <= maxskip; k++) {
                    ms_set_state(s0);
                    generate(&tpl, &m, &f, maze);
                    tries++;
                    int sc = score(&m, &f, sav, st);
                    for (int r = 0; r < 5; r++)
                        if (sc > best[r]) {
                            memmove(best + r + 1, best + r, (4 - r) * sizeof *best);
                            memmove(bseed + r + 1, bseed + r, (4 - r) * sizeof *bseed);
                            memmove(bskip + r + 1, bskip + r, (4 - r) * sizeof *bskip);
                            best[r] = sc; bseed[r] = (int)seed; bskip[r] = k;
                            break;
                        }
                    ms_set_state(s0);
                    ms_rand();
                    s0 = ms_state();
                }
            }
            printf("%ld tries, max score %d\n", tries, MAZE_W * MAZE_H + 24);
            for (int r = 0; r < 5; r++) printf("  score %d seed %d skip %d\n", best[r], bseed[r], bskip[r]);
            /* strict check of the best candidate: every bit of every cell + the 22 state words */
            ms_srand((unsigned)bseed[0]);
            for (int k = 0; k < bskip[0]; k++) ms_rand();
            generate(&tpl, &m, &f, maze);
            int same = 0;
            for (int y = 0; y < MAZE_H; y++)
                for (int x = 0; x < MAZE_W; x++) {
                    if (m.cell[y][x] == sav[y][x]) same++;
                    else printf("  diff (%d,%d) gen %04X sav %04X\n", x, y, m.cell[y][x], sav[y][x]);
                }
            int gst[22] = { f.slots[0], f.slots[1], f.slots[2], f.slots[3], f.slots[4], f.slots[5], 0, 0, 0,
                            f.guard_types[0], f.guard_types[1], f.guard_types[2], f.guard_types[3],
                            f.guard_types[4], f.guard_types[5], f.guard_types[6], f.robots_left,
                            f.robots_start, 0, f.start_x, f.start_y, f.start_dir };
            int sst = 0;
            for (int k = 0; k < 22; k++) sst += gst[k] == st[k];
            printf("strict: %d/%d cells identical, %d/22 state words identical\n", same, MAZE_W * MAZE_H, sst);
            return 0;
        }
    }
    return 1;
}
