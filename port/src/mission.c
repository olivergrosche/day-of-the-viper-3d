/* --missiontest SEED[,SEED...] [fight] [3d] [rt] [save]: a player that starts with empty boxes and has to win the game by its rules.
 * It walks cell by cell (classic view input), opens doors only with the card it found, picks up what it walks over,
 * installs and uses things by clicking the holding boxes, rides the turbolifts and shuttles through their questions,
 * loads all 25 disks, shoots Gar, uploads and reboots. Without "fight" the other robots are taken off the floors, so
 * the test is about the mission (can everything be reached and used?), not about luck in a fight.
 * 3d = walks freely in the 3D view instead of cell by cell; rt = shoots only at the centre of the view, like the trigger
 * of a gamepad; hints = reads the message in the communication room of every floor to its end; slow = like somebody new to it: late, inaccurate, without the shield; save = saves, starts the program anew and loads, every 400 steps.
 * Made after 1.1.2, where nobody had noticed that the disks could not be taken at all. */
#include "viper.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t *B_fb; static int B_slow, B_free, B_centre, B_save, B_saves; static char B_dir[512], B_how[80]; static int B_fight, B_steps, B_kills, B_log, B_hints, B_read[NUM_FLOORS];
enum { BOX0 = 17, FLOOR_OBJ = 53 };
static const int DX[5] = { 0, 0, 1, 0, -1 }, DY[5] = { 0, -1, 0, 1, 0 };
#define CELLC(x, y) (g->maze.cell[y][x])
#define TYPE(x, y) (CELLC(x, y) & 15)
#define THING(x, y) (CELLC(x, y) >> 4 & 0x7F)
static int px(const Game *g) { return (int)g->pl.x; }
static int py(const Game *g) { return (int)g->pl.y; }
static int box(const Game *g, int code) { for (int i = 0; i < 10; i++) if (g->inv[i] == code) return i; return -1; }
static int count(const Game *g, int a, int b) { int n = 0; for (int i = 0; i < 10; i++) n += g->inv[i] >= a && g->inv[i] <= b; return n; }
static int card(const Game *g) { int c = 0; for (int i = 0; i < 10; i++) if (g->inv[i] >= 1 && g->inv[i] <= 5 && g->inv[i] > c) c = g->inv[i]; return c; }
static int broken(const Game *g) { int n = 0; for (int i = 0; i < 13; i++) n += g->chip[i] == 2; return n; }
static int disks(const Game *g) { int n = 0; for (int i = 0; i < 5; i++) n += g->hdd[i]; return n; }
static void tick(Game *g, const Input *in, int frames)
{
    static const Input none;
    for (int i = 0; i < frames; i++) game_update(g, i == 0 && in ? in : &none, 1.0f / 60);
    for (int i = 0; g->gyro_phase && i < 2000; i++) game_update(g, &none, 1.0f / 60);
}
static void click(Game *g, int h) { Hotspot *b = &g->ui.hs[h]; ui_click(g, (b->x0 + b->x1) / 2, (b->y0 + b->y1) / 2, 1); ui_release(g); }
static void use_box(Game *g, int i) { g->ui.sel = -1; click(g, BOX0 + i); click(g, BOX0 + i); g->ui.sel = -1; tick(g, NULL, 1); }
static void drop_box(Game *g, int i) { g->ui.sel = -1; click(g, BOX0 + i); click(g, FLOOR_OBJ); g->ui.sel = -1; tick(g, NULL, 1); }

static int worth(const Game *g, int i)
{
    int c = g->inv[i];
    if (c <= 5) return c == card(g) && box(g, c) == i ? 100 : 1;
    if (c <= 10) return g->hdd[c - 6] < 5 ? 90 : 1;
    if (c == 0x2E) return 80;
    if (c == 0x22 || c == 0x21) return box(g, c) == i && !(c == 0x21 && box(g, 0x22) >= 0) ? 70 : 2;
    if (c <= 0x0F) return 30 + c;
    if (c >= 0x36 && c <= 0x3A) return 30 + c - 0x36;
    if (c == 0x28) return box(g, c) == i ? 45 : 2;
    return 5;
}
static int least(const Game *g) { int b = -1; for (int i = 0; i < 10; i++) if (g->inv[i] && (b < 0 || worth(g, i) < worth(g, b))) b = i; return b; }
/* use what helps now, drop what does not */
static void tidy(Game *g)
{
    g->ui.view_mode = 0;
    for (int again = 1, guard = 0; again && guard < 40; guard++) {
        again = 0;
        for (int i = 0; i < 10 && !again; i++) {
            int c = g->inv[i], go = 0;
            if (c >= 6 && c <= 10) go = g->chip[10] == 1 && g->hdd[c - 6] < 5;
            else if (c >= 0x0B && c <= 0x0F) go = g->pl.energy < (c == 0x0F ? 45 : c == 0x0E ? 70 : 85) || (c < 0x0D && g->pl.energy < 115);
            else if (c >= 0x10 && c <= 0x15) go = c - 0x0F > g->weapon_level;
            else if (c >= 0x16 && c <= 0x1A) go = c - 0x15 > g->shield_level;
            else if (c == 0x42) go = g->shield_level < 6;
            else if (c == 0x21) go = box(g, 0x22) < 0;
            else if (c == 0x25) go = 1;
            else if (c == 0x2A) go = box(g, 0x29) >= 0;
            else if (c == 0x2E) go = broken(g) > 0;
            else if (c == 0x28) go = box(g, 0x0F) >= 0 && (broken(g) > 0 || g->pl.damage > 90);
            else if (c == 0x27) go = box(g, 0x26) >= 0;
            else if (c >= 0x36 && c <= 0x3A) go = g->pl.damage > (c == 0x3A ? 75 : c == 0x39 ? 50 : 20);
            else if (c >= 0x45 && c <= 0x51) go = g->chip[c - 0x45] != 1;
            if (go) { use_box(g, i); again = 1; }
        }
    }
    while (count(g, 1, 0x51) > 7 && !THING(px(g), py(g))) {          /* keep three boxes free: the least useful thing stays here */
        int i = least(g); if (i < 0 || worth(g, i) >= 60) break;
        drop_box(g, i); if (g->inv[i]) break;
    }
}
static int wanted(const Game *g, int c)
{
    if (c >= 1 && c <= 5) return c > card(g);
    if (c >= 6 && c <= 10) return g->hdd[c - 6] < 5;
    if (c >= 0x0B && c <= 0x0F) return count(g, 0x0B, 0x0F) < 3 || g->pl.energy < 100;
    if (c >= 0x10 && c <= 0x15) return c - 0x0F > g->weapon_level;
    if (c >= 0x16 && c <= 0x1A) return c - 0x15 > g->shield_level;
    if (c == 0x42) return g->shield_level < 6;
    if (c == 0x21 || c == 0x22) return box(g, 0x21) < 0 && box(g, 0x22) < 0;
    if (c == 0x2E) return broken(g) > 0 || box(g, 0x2E) < 0;
    if (c == 0x25) return 1;
    if (c == 0x28) return box(g, c) < 0;
    if (c == 0x2A) return box(g, 0x29) >= 0;
    if (c == 0x29) return box(g, 0x29) < 0 && box(g, 0x2A) >= 0;
    if (c >= 0x36 && c <= 0x3A) return count(g, 0x36, 0x3A) < 3 || g->pl.damage > 20;
    if (c >= 0x45 && c <= 0x51) return g->chip[c - 0x45] != 1;
    return 0;
}
static int is_trap(const Game *g, int x, int y)
{
    static const int chip[6] = { 0, 1, 2, 3, 4, 7 }; int c = THING(x, y);
    return TYPE(x, y) >= 2 && TYPE(x, y) != 3 && c >= 0x3B && c <= 0x40 && g->chip[chip[c - 0x3B]] != 1;
}
/* next cell on the way to the nearest goal: kind 0 = a wanted thing, else the cell type; returns steps, 0 here, -1 none */
static uint8_t B_skip[NUM_FLOORS][MAZE_H][MAZE_W];
static int way(const Game *g, int kind, int traps, int *nx, int *ny, int *gx, int *gy)
{
    static int qx[MAZE_W * MAZE_H], qy[MAZE_W * MAZE_H], from[MAZE_H][MAZE_W], dist[MAZE_H][MAZE_W];
    memset(from, -1, sizeof from); int h = 0, n = 1; qx[0] = px(g); qy[0] = py(g); from[qy[0]][qx[0]] = 4; dist[qy[0]][qx[0]] = 0;
    while (h < n) {
        int x = qx[h], y = qy[h++], t = TYPE(x, y), c = THING(x, y), lit = game_is_lit(g, x, y);
        int goal = kind ? t == kind : t != 3 && dist[y][x] > 0 && lit && wanted(g, c) && !B_skip[g->floor][y][x];
        if (goal) {
            *gx = x; *gy = y; int d = dist[y][x]; if (!d) return 0;
            while (dist[y][x] > 1) { int k = from[y][x]; x -= DX[k + 1]; y -= DY[k + 1]; }
            *nx = x; *ny = y; return d;
        }
        for (int k = 0; k < 4; k++) {
            int X = x + DX[k + 1], Y = y + DY[k + 1];
            if (X < 0 || Y < 0 || X >= MAZE_W || Y >= MAZE_H || from[Y][X] >= 0) continue;
            int T = TYPE(X, Y);
            if (T < 2 || (T == 3 && !game_has_card(g, X, Y)) || (!traps && is_trap(g, X, Y))) continue;
            if (t >= 4 && T != 3 && T != 2) continue;               /* out of a room only through its door */
            if (T >= 4 && t != 3 && t != 2) continue;
            from[Y][X] = k; dist[Y][X] = dist[y][x] + 1; qx[n] = X; qy[n++] = Y;
        }
    }
    return -1;
}
static float turn_to(float a, float want) { float d = want - a; while (d > 3.14159265f) d -= 6.2831853f; while (d < -3.14159265f) d += 6.2831853f; return d; }
static void face(Game *g, int h)
{
    if (B_free) {
        for (int i = 0; i < 200; i++) { float d = turn_to(g->pl.a, (h - 2) * 1.5707963f); Input in = {0}; if (fabsf(d) < 0.02f) return; in.turn_rate = d > 0.05f ? 1.4f : d < -0.05f ? -1.4f : 0; if (!in.turn_rate) in.turn = d; game_update(g, &in, 1.0f / 60); }
        return;
    }
    for (int i = 0; i < 4 && ui_heading(g) != h; i++) { Input in = {0}; in.turn_rate = (h - ui_heading(g) + 4) % 4 == 3 ? -1.0f : 1.0f; tick(g, &in, 2); }
}
static int robot_near(const Game *g, int *h)
{
    for (int k = 1; k <= 4; k++) for (int i = 0; i < MAX_ROBOTS; i++) if (g->robots[i].alive && g->robots[i].cx == px(g) + DX[k] && g->robots[i].cy == py(g) + DY[k]) { *h = k; return i; }
    return -1;
}
/* shoots at the hot spot of the robot next to it until one of the two is gone */
static void fight(Game *g)
{
    int h, i;
    for (int shots = 0; (i = robot_near(g, &h)) >= 0 && !g->end_state && shots < 400; shots++) {
        face(g, h);
        g->ui.weapon_on = 1; g->ui.view_mode = 0; render_frame(g, B_fb);
        int s = -1; for (int k = 0; k < g->spr_n; k++) if (g->spr[k].robot == i) s = k;
        Input in = {0};
        if (B_centre && s >= 0) {                                   /* turn until the middle of the robot is in the middle of the view, then the trigger */
            long T = EXE_FAR + 0x112A + g->robots[i].type * 32 + 20 + 4 * (g->spr[s].frame >= 2 ? g->spr[s].frame - 2 : 0);
            float bx = ((exe_u16(T) & 255) + (exe_u16(T + 2) & 255)) / 2.0f + 0.5f, at = (g->spr[s].x0 + bx * (g->spr[s].x1 - g->spr[s].x0) / 32) / (VIEW_W * UI_SCALE) * 2 - 1;
            for (int k = 0; k < 20 && fabsf(at) > 0.03f && B_free; k++) {
                Input tr = {0}; tr.turn = at * 0.35f; game_update(g, &tr, 1.0f / 60); render_frame(g, B_fb); int q = -1; for (int z = 0; z < g->spr_n; z++) if (g->spr[z].robot == i) q = z; if (q < 0) break;
                at = (g->spr[q].x0 + bx * (g->spr[q].x1 - g->spr[q].x0) / 32) / (VIEW_W * UI_SCALE) * 2 - 1;
            }
            if (B_slow) { Input tr = {0}; tr.turn = (rand() % 200 - 100) * 0.0012f; game_update(g, &tr, 1.0f / 60); render_frame(g, B_fb); }
            if (g->pl.weapon_temp <= 21) in.fire = in.aim_set = in.aim_free_y = 1;
        }
        else if (s >= 0 && g->spr[s].frame >= 2 && g->pl.weapon_temp <= 21) {
            long T = EXE_FAR + 0x112A + g->robots[i].type * 32 + 8 + 4 * (g->spr[s].frame - 2);
            float hx = ((exe_u16(T) & 255) + (exe_u16(T + 2) & 255)) / 2.0f + 0.5f, hy = ((exe_u16(T + 1) & 255) + (exe_u16(T + 3) & 255)) / 2.0f + 0.5f;
            in.fire = in.aim_set = 1;
            in.aim_x = (g->spr[s].x0 + hx * (g->spr[s].x1 - g->spr[s].x0) / 32) / (VIEW_W * UI_SCALE) * 2 - 1;
            in.aim_y = (g->spr[s].y0 + hy * (g->spr[s].y1 - g->spr[s].y0) / 34) / (VIEW_H * UI_SCALE) * 2 - 1;
        }
        tick(g, &in, B_slow ? 40 : 20);
        if (!g->robots[i].alive) B_kills++;
        if (B_slow ? g->pl.damage > 65 || g->pl.energy < 45 : g->pl.damage > 20 || g->pl.energy < 85) tidy(g);
    }
    g->ui.weapon_on = 0;
}
static void clear_robots(Game *g) { if (!B_fight) for (int i = 0; i < MAX_ROBOTS; i++) if (g->robots[i].type != 8) g->robots[i].alive = 0; }
static int cells_differ(const Game *a, const Game *b) { for (int y = 0; y < MAZE_H; y++) for (int x = 0; x < MAZE_W; x++) if ((a->maze.cell[y][x] ^ b->maze.cell[y][x]) & 0x8FFF) return 1; return 0; }   /* without the robots' bits */
/* one step to a neighbour cell; 0 = it did not work */
static int step_to(Game *g, int x, int y)
{
    int h; clear_robots(g); if (robot_near(g, &h) >= 0) fight(g);
    if (g->end_state) return 0;
    for (h = 1; h <= 4; h++) if (px(g) + DX[h] == x && py(g) + DY[h] == y) break;
    if (h > 4) return 0;
    int ox = px(g), oy = py(g);
    if (B_free) {                                                   /* the left stick forward, the right one steering, as people do */
        for (int i = 0; i < 400 && !g->end_state; i++) {
            float dx = x + 0.5f - g->pl.x, dy = y + 0.5f - g->pl.y; if (dx * dx + dy * dy < 0.03f) break;
            float d = turn_to(g->pl.a, atan2f(dy, dx)); Input in = {0}; in.turn_rate = d > 0.1f ? 1.4f : d < -0.1f ? -1.4f : d * 10; in.move = fabsf(d) < 0.6f ? 1 : 0;
            int k; if ((i & 7) == 0 && robot_near(g, &k) >= 0) { fight(g); continue; }
            game_update(g, &in, 1.0f / 60); for (int w = 0; g->gyro_phase && w < 2000; w++) { static const Input none; game_update(g, &none, 1.0f / 60); }
            if (abs(px(g) - ox) + abs(py(g) - oy) > 1) break;        /* teleported */
        }
        B_steps++; tidy(g);
    } else {
    face(g, h); Input in = {0}; in.move = 1; tick(g, &in, 2); tick(g, NULL, 14); B_steps++; tidy(g);
    }
    if (B_save && B_steps % 400 == 0 && !g->end_state) {             /* save, start the program anew, load, go on */
        static Game *old; if (!old) old = malloc(sizeof *old);
        memcpy(old, g, sizeof *g); int ok = game_save(g); memset(g, 0, sizeof *g); game_init(g, B_dir); snprintf(g->savepath, sizeof g->savepath, "%s", old->savepath); ok &= game_load(g); game_set_classic(g, !B_free); B_saves++;
        if (!ok || memcmp(old->inv, g->inv, sizeof g->inv) || memcmp(old->hdd, g->hdd, sizeof g->hdd) || memcmp(old->chip, g->chip, sizeof g->chip) || old->floor != g->floor || cells_differ(old, g) || (int)old->pl.x != (int)g->pl.x || (int)old->pl.energy != (int)g->pl.energy)
            { printf("  SAVE FAILED at step %d: written and read %d, boxes %s, cells %s\n", B_steps, ok, memcmp(old->inv, g->inv, sizeof g->inv) ? "differ" : "same", cells_differ(old, g) ? "differ" : "same"); }
    }
    return px(g) != ox || py(g) != oy;
}
static int go(Game *g, int kind)
{
    int nx = 0, ny = 0, gx = 0, gy = 0, bad = 0;
    for (int n = 0; n < 3000 && !g->end_state; n++) {
        int d = way(g, kind, 0, &nx, &ny, &gx, &gy); if (d < 0) d = way(g, kind, 1, &nx, &ny, &gx, &gy);
        if (d < 0) return 0;
        if (d == 0) return 1;
        if (!step_to(g, nx, ny)) { if (++bad > 30) { if (B_log) fprintf(stderr, "      stuck on floor %d at %d,%d before %d,%d type %d content %02X, heading %d, going for %s at %d,%d, msg %s\n", g->floor, px(g), py(g), nx, ny, TYPE(nx, ny), THING(nx, ny), ui_heading(g), kind ? "a room" : item_name(THING(gx, gy)), gx, gy, g->ui.msg); return 0; } } else bad = 0;
        if (!kind && px(g) == gx && py(g) == gy && count(g, 1, 0x51) == 10 && wanted(g, THING(gx, gy))) { drop_box(g, least(g)); tidy(g); }     /* full: swap it for the least useful thing */
        if (!kind && px(g) == gx && py(g) == gy) { if (wanted(g, THING(gx, gy))) { B_skip[g->floor][gy][gx] = 1; if (B_log) fprintf(stderr, "      left %s on floor %d at %d,%d type %d, boxes %d\n", item_name(THING(gx, gy)), g->floor, gx, gy, TYPE(gx, gy), count(g, 1, 0x51)); } return 1; }     /* still there: the boxes are full of better things */
    }
    return 0;
}
static int ask(Game *g, int prompt)                                  /* use the room the Viper stands in, from whatever side */
{
    for (int k = 0; k < 4; k++) { g->ui.view_mode = 0; game_room_activate(g); if (g->ui.prompt == prompt) { ui_answer(g, 1); tick(g, NULL, 2); return 1; } face(g, ui_heading(g) % 4 + 1); }
    return 0;
}
static int travel(Game *g, int to)
{
    for (int n = 0; n < 12 && g->floor != to && !g->end_state; n++) {
        int b = g->floor / 5, tb = to / 5, f = b == tb ? to % 5 : tb > b ? 4 : 0, was = g->floor;
        if (g->floor % 5 != f) { if (!go(g, 5) || !ask(g, 4) || g->ui.view_mode != 1) return 0; ui_lift_choose(g, f); }
        else if (!go(g, 4) || !ask(g, 5)) return 0;
        clear_robots(g); tick(g, NULL, 2); if (g->floor == was) return 0;
    }
    return g->floor == to;
}
/* reads this floor's message like a player: walks there, uses the room, waits until the last line is typed */
static void read_hint(Game *g)
{
    if (!B_hints || B_read[g->floor] || g->chip[5] != 1 || !go(g, 12)) return;
    for (int k = 0; k < 4 && !g->ui.view_mode; k++) { game_room_activate(g); if (!g->ui.view_mode) face(g, ui_heading(g) % 4 + 1); }
    if (g->ui.view_mode != 2) { if (B_log) fprintf(stderr, "      floor %d: no text, %s\n", g->floor, g->ui.msg); return; }
    int f = g->floor, t = 0; while (g->ui.view_mode == 2 && g->ui.text_done < g->ui.text_n && t++ < 60 * 60) tick(g, NULL, 1);
    B_read[f] = g->ui.view_mode == 2 && g->ui.text_n > 5 && g->ui.text_done >= g->ui.text_n && !strncmp(g->ui.text[0], "TO: ", 4);
    g->ui.view_mode = 0;
}
static int floor_disk(const Game *g, int f) { const Maze *m = f == g->floor ? &g->maze : &g->saved_maze[f]; if (!g->visited[f]) return 1; for (int y = 0; y < MAZE_H; y++) for (int x = 0; x < MAZE_W; x++) { int c = m->cell[y][x]; if ((c & 15) == 8 && (c >> 4 & 0x7F) == 6 + f / 5) return 1; } return 0; }

static int one_mission(Game *g, unsigned seed, const char *datadir)
{
    static char env[32]; snprintf(env, sizeof env, "VIPER_SEED=%u", seed); putenv(env);
    memset(g, 0, sizeof *g); if (!game_init(g, datadir)) return 0;
    memset(B_skip, 0, sizeof B_skip); memset(B_read, 0, sizeof B_read); B_steps = B_kills = 0; game_set_classic(g, !B_free); g->shield_on = B_fight && (!B_slow || strstr(B_how, "shield")); B_saves = 0; { const char *tmp = getenv("TEMP"); snprintf(g->savepath, sizeof g->savepath, "%s/viper_mission_%u_%d%d%d.sav", tmp ? tmp : ".", seed, B_fight, B_free, B_centre); } clear_robots(g);
    int stuck = 0;
    for (int pass = 0; pass < 8 && !g->end_state && !(disks(g) == 25 && g->chip[6] == 1); pass++) {
        memset(B_skip, 0, sizeof B_skip);
        int before = disks(g) * 100 + card(g) * 10 + (g->chip[10] == 1) + (g->chip[6] == 1);
        for (int k = 0; k < 25 && !g->end_state; k++) {
            int f = pass % 2 ? 24 - k : k; if (pass && !floor_disk(g, f) && g->chip[10] == 1 && g->chip[6] == 1) continue;
            if (!travel(g, f)) { if (B_log) fprintf(stderr, "    no way from floor %d to %d (card %d)\n", g->floor, f, card(g)); continue; }
            while (!g->end_state && go(g, 0)) { }
            read_hint(g);
            if (B_log) fprintf(stderr, "    pass %d floor %2d: card %d, disks %2d, controller %d, interface %d, energy %.0f, damage %.0f, steps %d\n", pass, f, card(g), disks(g), g->chip[10], g->chip[6], g->pl.energy, g->pl.damage, B_steps);
        }
        if (disks(g) * 100 + card(g) * 10 + (g->chip[10] == 1) + (g->chip[6] == 1) == before && ++stuck > 1) break;
    }
    int ok = !g->end_state && disks(g) == 25 && g->chip[6] == 1;
    if (B_log && !ok) for (int f = 0; f < 25; f++) if (g->visited[f] && floor_disk(g, f)) {       /* why is a disk still there? */
        int at = travel(g, f), nx, ny, gx = -1, gy = -1, d = way(g, 8, 1, &nx, &ny, &gx, &gy), X = -1, Y = -1;
        for (int y = 0; y < MAZE_H; y++) for (int x = 0; x < MAZE_W; x++) if (TYPE(x, y) == 8) { X = x; Y = y; }
        fprintf(stderr, "    missing disk on floor %d: got there %d, terminal at %d,%d content %02X%s, way %d, skipped %d, boxes %d, emitter %d/%d, hdd %d\n      around:", f, at, X, Y, THING(X, Y), CELLC(X, Y) & 0x800 ? " DARK" : "", d, B_skip[f][Y][X], count(g, 1, 0x51), box(g, 0x21), box(g, 0x22), g->hdd[f / 5]);
        for (int k = 1; k <= 4; k++) fprintf(stderr, " %d/%02X", TYPE(X + DX[k], Y + DY[k]), THING(X + DX[k], Y + DY[k]));
        fprintf(stderr, "\n");
    }
    if (ok && travel(g, 24)) {                                       /* Gar, the computer, the terminal */
        int nx, ny, gx, gy;
        if (way(g, 10, 1, &nx, &ny, &gx, &gy) >= 0) go(g, 10);
        for (int i = 0; i < MAX_ROBOTS && !(g->gar_state & 1) && !g->end_state; i++) if (g->robots[i].alive && g->robots[i].type == 8)
            for (int n = 0; n < 4000 && g->robots[i].alive && !g->end_state; n++) { int h; if (robot_near(g, &h) >= 0) { fight(g); continue; }     /* he comes by himself once the Viper is near */
                static int q; int k = 1 + q++ % 4, X = px(g) + DX[k], Y = py(g) + DY[k]; if (TYPE(X, Y) == 2 && !is_trap(g, X, Y)) step_to(g, X, Y); else tick(g, NULL, 30); }
        if (g->gar_state & 1 && go(g, 10)) ask(g, 9);
        if (g->gar_state == 3 && go(g, 8)) for (int k = 0; k < 4 && !g->end_state; k++) { game_room_activate(g); face(g, ui_heading(g) % 4 + 1); }
    }
    if (B_save) remove(g->savepath);
    printf("seed %5u: %s  %d saves, disks %2d/25, card %d, controller %d, interface %d, Gar %s, mission state %d, end %d, %d steps, %d robots shot, energy %.0f, damage %.0f, floor %d\n", seed, g->end_state == 3 ? "WON " : "LOST",
           B_saves, disks(g), card(g), g->chip[10], g->chip[6], g->gar_state & 1 ? "dead" : "alive", g->gar_state, g->end_state, B_steps, B_kills, g->pl.energy, g->pl.damage, g->floor);
    int hints = 0; for (int f = 0; f < NUM_FLOORS; f++) hints += B_read[f]; if (B_hints) printf("            messages read on %d of %d floors\n", hints, NUM_FLOORS);
    return g->end_state == 3 && (!B_hints || hints == NUM_FLOORS);
}
int mission_main(Game *g, const char *datadir, const char *seeds, const char *how, uint32_t *fb)
{
    char dir[512]; snprintf(dir, sizeof dir, "%s", datadir); snprintf(B_dir, sizeof B_dir, "%s", datadir); snprintf(B_how, sizeof B_how, "%s", how); B_fb = fb; B_fight = strstr(how, "fight") != NULL; B_free = strstr(how, "3d") != NULL; B_centre = strstr(how, "rt") != NULL; B_save = strstr(how, "save") != NULL; B_slow = strstr(how, "slow") != NULL; B_hints = strstr(how, "hints") != NULL; B_log = getenv("VIPER_LOG") != NULL; int n = 0, won = 0;
    for (const char *s = seeds; *s;) { char *e; unsigned seed = (unsigned)strtoul(s, &e, 0); if (e == s) break; n++; won += one_mission(g, seed, dir); s = *e == ',' ? e + 1 : e; }
    printf("mission test: %d of %d won, %d failures\n", won, n, n - won); return n && won == n ? 1 : -1;
}
