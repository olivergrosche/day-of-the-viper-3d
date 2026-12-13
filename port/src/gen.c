/* Day of the Viper – floor generator, a 1:1 rebuild of the original (see REVERSE.md › Floor generator).
 *   gen_floor        0x03278   runs once per floor on the first visit (template MAZE<n>.SDW -> MAZE<n>.WK)
 *   run_maze_script  0x03876   per-maze setup script, table DS:0x515E
 *   hide_area        0x0371E
 *   random           0x01EF2   rand() % n with the Microsoft C 5.x rand (0x1669A)
 * Cell word: bits 0-3 type, 4-10 content (item code / door colour 0x79+c), 11 hidden (0x800),
 * 12-14 robot slot+1. All arithmetic is 16 bit like the original. */
#include <string.h>
#include "viper.h"

#define CELL(m, x, y) ((m)->cell[(y)][(x)])

/* ---- Microsoft C rand ---- */
static uint32_t ms_seed = 1;
void ms_srand(unsigned seed) { ms_seed = seed & 0xFFFF; }
int ms_rand(void)
{
    ms_seed = ms_seed * 0x343FDu + 0x269EC3u;
    return (int)((ms_seed >> 16) & 0x7FFF);
}
int game_random(int n) { return n > 0 ? ms_rand() % n : 0; }
uint32_t ms_state(void) { return ms_seed; }
void ms_set_state(uint32_t s) { ms_seed = s; }

/* ---- tables in the original program ---- */
#define T_SCRIPTS   (EXE_DS + 0x515E)       /* maze_scripts */
#define T_ROOMITEMS (EXE_FAR + 0x0004)      /* room_item_table, word[26] */
#define T_ITEMS     (EXE_FAR + 0x07B4)      /* item_table: name of item c at +10c, icon rect at +10c-8 */
#define NUM_ITEMS   0x57

static int sw(long lin) { return (int16_t)exe_u16(lin); }

const char *item_name(int code)
{
    if (code < 0 || code >= NUM_ITEMS) return "";
    return exe_str(EXE_DS + exe_u16(T_ITEMS + code * 10));
}

void item_rect(int code, int *x0, int *y0, int *x1, int *y1)
{
    if (code < 0 || code >= NUM_ITEMS) code = 0;
    long r = T_ITEMS - 8 + code * 10;          /* the icon rect precedes the name in each record */
    *x0 = exe_u16(r); *y0 = exe_u16(r + 2); *x1 = exe_u16(r + 4); *y1 = exe_u16(r + 6);
}

static int room_item(int i) { return exe_u16(T_ROOMITEMS + i * 2); }

static void set_content(Maze *m, int x, int y, int code)
{
    int c = CELL(m, x, y);
    CELL(m, x, y) = (uint16_t)((code * 16 + c) - (c & 0x7F0));
}

/* pos word = y*128 + x*2 (signed C division, as the original) */
static void decode_pos(int w, int *x, int *y)
{
    int yy = w / 128;
    *y = yy;
    *x = (w - yy * 128) / 2;
}

static int in_grid(int x, int y) { return x >= 0 && y >= 0 && x < MAZE_W && y < MAZE_H; }

/* hide_area 0x0371E: set bit 0x800 in a random 10x10 block (not on type-4 cells) */
static void hide_area(Maze *m, const Floor *f)
{
    int x0 = game_random(39); if (x0 < 0) x0 = 0;
    int x1 = x0 + 10;         if (x1 > 39) x1 = 39;
    int y0 = game_random(21); if (y0 < 0) y0 = 0;
    int y1 = y0 + 10;         if (y1 > 21) y1 = 21;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            int c = CELL(m, x, y);
            if ((c & 15) != 4) CELL(m, x, y) = (uint16_t)((c - (c & 0x800)) + 0x800);
        }
    if (in_grid(f->start_x, f->start_y) && (CELL(m, f->start_x, f->start_y) & 0x800))
        CELL(m, f->start_x, f->start_y) -= 0x800;
}

/* load a robot type into the next slot (load_guard + 0x0514E in the original) */
static void load_guard_slot(Floor *f, int *next, int type)
{
    f->guard_slot = *next;
    if (f->guard_slot < 8) f->guard_types[f->guard_slot] = type;
    (*next)++;
}

static void put_robot(Maze *m, Floor *f, int x, int y, int clear)
{
    int c = CELL(m, x, y);
    int v = f->guard_slot * 0x1000 + c - (clear ? (c & 0x7000) : 0);
    CELL(m, x, y) = (uint16_t)(v + 0x1000);
    f->robots_left++;
}

/* random cell: y first, then x (order of the original's random() calls) */
static void random_cell(int *x, int *y)
{
    *y = game_random(21);
    *x = game_random(39);
}

static long script_start(int maze)
{
    long p = T_SCRIPTS;
    for (int seen = 0; seen != maze; p += 2)
        if (exe_u16(p) == 0xFFFF) seen++;
    return p;
}

/* run_maze_script 0x03876 */
static void run_maze_script(Maze *m, Floor *f, int maze)
{
    long p = script_start(maze);
    int next_slot = 0;
    decode_pos(sw(p), &f->start_x, &f->start_y);
    f->start_dir = sw(p + 2);
    p += 4;
    for (int guard = 0; guard < 4000; guard++) {      /* the original has no limit; data always ends */
        int op = sw(p); p += 2;
        int x, y, n, code;
        switch (op) {
        case -1:
            return;
        case 0:                                        /* set cell type */
            decode_pos(sw(p), &x, &y);
            if (in_grid(x, y)) {
                int c = CELL(m, x, y);
                CELL(m, x, y) = (uint16_t)((sw(p + 2) + c) - (c & 15));
            }
            p += 4;
            break;
        case 1:                                        /* items on random floor/room cells */
        case 6:                                        /* items on random floor cells */
            n = sw(p); p += 2;
            for (int i = 0; i < n; i++)
                for (;;) {
                    random_cell(&x, &y);
                    int c = CELL(m, x, y), t = c & 15;
                    if ((t == 2 || (op == 1 && t == 4)) && (c & 0x7F0) == 0) {
                        code = sw(p);
                        if (code > 0x51) code = 0x0B;
                        set_content(m, x, y, code);
                        p += 2;
                        break;
                    }
                }
            break;
        case 2:                                        /* random room items into empty slots */
            n = sw(p); p += 2;
            for (int i = 0; i < n; i++)
                for (;;) {
                    int s = game_random(6);
                    if (f->slots[s] == 0) { f->slots[s] = room_item(game_random(maze + 2)); break; }
                }
            break;
        case 3:
            hide_area(m, f);
            break;
        case 4: {                                      /* robots at fixed positions */
            n = sw(p);
            long q = p - 2;                            /* q -> op word, pairs at q+4.. */
            for (int i = 0; i < n; i++) {
                int type = sw(q + 4);
                if (f->guard_slot < 7) {
                    int fresh = 1;
                    for (int k = 0; k < f->guard_slot; k++)   /* (sic: the last slot is not checked) */
                        if (f->guard_types[k] == type) fresh = 0;
                    if (fresh) load_guard_slot(f, &next_slot, type);
                }
                decode_pos(sw(q + 6), &x, &y);
                if (in_grid(x, y)) put_robot(m, f, x, y, 1);
                q += 4;
            }
            p = q + 4;
            break;
        }
        case 5: {                                      /* n robots of one type on random floor */
            n = sw(p);
            int type = sw(p + 2);
            p += 4;
            if (f->guard_slot < 7) load_guard_slot(f, &next_slot, type);
            for (int i = 0; i < n; i++)
                for (;;) {
                    random_cell(&x, &y);
                    int c = CELL(m, x, y);
                    if ((c & 15) == 2 && (c & 0x7000) == 0) { put_robot(m, f, x, y, 0); break; }
                }
            break;
        }
        case 7:                                        /* given items into empty slots */
            n = sw(p); p += 2;
            for (int i = 0; i < n; i++)
                for (;;) {
                    int s = game_random(6);
                    if (f->slots[s] == 0) {
                        code = sw(p);
                        if (code > 0x51) code = 0x0B;
                        f->slots[s] = code;
                        p += 2;
                        break;
                    }
                }
            break;
        case 8:                                        /* item at fixed positions */
            n = sw(p);
            code = sw(p + 2);
            if (code > 0x51) code = 0x0B;
            p += 4;
            for (int i = 0; i < n; i++) {
                decode_pos(sw(p), &x, &y);
                if (in_grid(x, y)) set_content(m, x, y, code);
                p += 2;
            }
            break;
        default:                                       /* unknown words are skipped */
            break;
        }
    }
}

/* gen_floor 0x03278. m must hold the template (MAZE<maze>.SDW). */
void gen_floor(Maze *m, Floor *f, int maze)
{
    memset(f, 0, sizeof *f);
    f->maze = maze;
    f->building = maze / 5 + 1;
    f->floor = maze % 5 + 1;
    for (int i = 0; i < 8; i++) f->guard_types[i] = -1;
    int b = f->building, room = 13;

    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            int c = CELL(m, x, y), t = c & 15;
            if (t == 2) {
                c -= c & 0x7000;
            } else if (t == 3) {                       /* door colour 0x79 + random(building) */
                c = (game_random(b) * 16 + c) - (c & 0x7F0) + 0x790;
            } else if (t == 4) {                       /* room: every 5th diagonal gets an item */
                if ((x + y) % 5 == 0)
                    c = (room_item(game_random(maze + 2)) * 16 + c) - (c & 0x7F0);
                c = (room + c) - (c & 15);             /* types 13, 14, 15 in turn */
                if (++room > 15) room = 13;
            }
            CELL(m, x, y) = (uint16_t)c;
        }

    run_maze_script(m, f, maze);

    for (int t = 6; t < 13; t++) {                     /* special rooms 6..12 except 10 */
        if (t == 10) continue;
        for (;;) {
            int x, y;
            random_cell(&x, &y);
            int c = CELL(m, x, y);
            if ((c & 15) > 12) {
                c = (t + c) - (c & 15);
                if (t == 8) c = (b * 16 + c) - (c & 0x7F0) + 0x50;   /* data disk of this building */
                CELL(m, x, y) = (uint16_t)c;
                break;
            }
        }
    }

    for (int i = 0; i < b + 5; i++)                    /* hazards 0x3B.. on empty floor cells */
        for (;;) {
            int x, y;
            random_cell(&x, &y);
            int c = CELL(m, x, y);
            if ((c & 15) == 2 && (c & 0x7F0) == 0) {
                CELL(m, x, y) = (uint16_t)(game_random(b + 1) * 16 + c + 0x3B0);
                break;
            }
        }

    f->robots_start = f->robots_left;

    static const int nb[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
    for (int y = 0; y < MAZE_H; y++)                   /* doors next to normal rooms: any colour */
        for (int x = 0; x < MAZE_W; x++) {
            if ((CELL(m, x, y) & 15) <= 12) continue;
            for (int k = 0; k < 4; k++) {
                int nx = x + nb[k][0], ny = y + nb[k][1];
                if (!in_grid(nx, ny) || (CELL(m, nx, ny) & 15) != 3) continue;
                int c = CELL(m, nx, ny);
                CELL(m, nx, ny) = (uint16_t)((game_random(5) * 16 + c) - (c & 0x7F0) + 0x790);
            }
        }

    if (in_grid(f->start_x, f->start_y))               /* nothing on the start cell */
        CELL(m, f->start_x, f->start_y) &= (uint16_t)~0x7F0;
}

/* new_game 0x02DC8 after gen_floor(0): no robots right next to the start */
void gen_new_game_fixup(Maze *m)
{
    for (int y = 1; y <= 3; y++) CELL(m, 1, y) &= (uint16_t)~0x7000;
}
