/* One check for every difference from the original found in January 2027 (numbers of the review).
 *   bash tests/rules.sh [folder with other sources]      wanted: 0 failures; the sources of 1.1.3 fail nearly all of them */
#define main port_main
#include "main.c"
#undef main
static int fails; static Game *g;
#define T(c, ...) do { int k_ = (c); fprintf(stderr, "%s ", k_ ? "ok  " : "FAIL"); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); fails += !k_; } while (0)
static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
static void fresh(int floor) { char d[512]; snprintf(d, sizeof d, "%s", g->datadir); memset(g, 0, sizeof *g); game_init(g, d); if (floor) game_load_floor(g, floor); for (int i = 0; i < MAX_ROBOTS; i++) g->robots[i].alive = 0; g->ui.lmode = 1; }
static void at(int x, int y, int h) { g->pl.x = x + .5f; g->pl.y = y + .5f; g->pl.a = (h - 2) * 1.5707963f; g->last_cx = x; g->last_cy = y; }
static int room(int type, int *x, int *y, int *h) { for (*y = 0; *y < MAZE_H; ++*y) for (*x = 0; *x < MAZE_W; ++*x) if ((g->maze.cell[*y][*x] & 15) == type) for (*h = 1; *h <= 4; ++*h) { int X = *x - dx[*h], Y = *y - dy[*h]; if (X >= 0 && Y >= 0 && X < MAZE_W && Y < MAZE_H && (g->maze.cell[Y][X] & 15) == 3) return 1; } return 0; }
static int corridor(int *x, int *y, int n) { for (*y = 1; *y < MAZE_H - 1; ++*y) for (*x = 1; *x < MAZE_W - n; ++*x) { int ok = 1; for (int k = 0; k < n; k++) ok &= (g->maze.cell[*y][*x + k] & 0x8FF) == 2 && !(g->maze.cell[*y][*x + k] & 0x7F0); if (ok) return 1; } return 0; }
static void ticks(int n) { static const Input none; for (int i = 0; i < n; i++) game_update(g, &none, 1 / 60.f); }
static void robot(int i, int type, int x, int y, float hp) { Robot *r = &g->robots[i]; memset(r, 0, sizeof *r); r->alive = 1; r->type = type; r->hp = r->maxhp = hp; r->cx = x; r->cy = y; r->x = x + .5f; r->y = y + .5f; g->fl.robots_left++; }
static void cub(int i) { long r = EXE_FAR + 0x0F56 + i * 10; game_set_classic(g, 1); ui_click(g, (exe_u16(r) + exe_u16(r + 4)) / 2, (exe_u16(r + 2) + exe_u16(r + 6)) / 2, 1); }   /* the original's places = classic view */
static int thing(int x, int y) { return g->maze.cell[y][x] >> 4 & 0x7F; }
static void lay(int x, int y, int c) { g->maze.cell[y][x] = (uint16_t)((g->maze.cell[y][x] & ~0x7F0) | c << 4); }
int main(int ac, char **av)
{
    SDL_SetMainReady(); SDL_Init(0); g = calloc(1, sizeof *g); snprintf(g->datadir, sizeof g->datadir, "%s", av[1]); int x, y, h;
    fresh(0); room(9, &x, &y, &h); at(x, y, h); g->storage_open[0] = 1; g->fl.slots[0] = 0x30; g->ui.view_mode = 4; cub(0); cub(0); ticks(2); T(g->pl.damage < 5 && g->fl.slots[0] == 0x30, "1  toxic waste in a cubicle does nothing (damage %.0f)", g->pl.damage);
    g->ui.sel = -1; g->inv[0] = 0; cub(0); click_hs(g, 17, 1); T(g->inv[0] == 0x30 && !g->fl.slots[0], "1  but it can be moved into a holding box");
    fresh(0); room(8, &x, &y, &h); g->maze.cell[y][x] |= 0x800; at(x, y, h); click_hs(g, 53, 1); click_hs(g, 17, 1); T(g->inv[0] == 6, "2  a disk in a dark room can be taken without a lamp");
    fresh(0); corridor(&x, &y, 4); at(x, y, 2); robot(0, 14, x + 2, y, 200); walk(g, 1, 120); T((int)g->pl.x == x + 1 && g->robots[0].cx == x + 2, "3  a robot stands in the way in 3D (Viper in cell %d, robot %d)", (int)g->pl.x - x, g->robots[0].cx - x);
    fresh(0); corridor(&x, &y, 4); at(x, y, 2); robot(0, 14, x + 2, y, 200); for (int k = 0; k < 3; k++) g->maze.cell[y][x + k + 1] |= 0x800; walk(g, 1, 120); T((int)g->pl.x > x + 1, "3  in the dark it is pushed aside");
    fresh(0); corridor(&x, &y, 3); at(x, y, 2); lay(x, y, 0x0C); g->ui.sel = -1; click_hs(g, 53, 1); int s = g->ui.sel; walk(g, 1, 40); T(s == 53 && g->ui.sel < 0, "4  the choice ends when the Viper walks on");
    fresh(0); room(9, &x, &y, &h); at(x, y, h); g->storage_open[0] = 1; g->fl.slots[2] = 0x0E; g->ui.view_mode = 4; cub(2); g->ui.view_mode = 0; ticks(2); click_hs(g, 17, 1); T(g->inv[0] == 0 && g->fl.slots[2] == 0x0E, "4  nothing flies out of a cubicle that is out of sight");
    fresh(0); g->inv[0] = 0x0B; g->ui.sel = 17; at(9, 10, 2); g->ui.ptr_x = 250; g->ui.ptr_y = 60; for (int k = 0; k < 4 && ui_hotspot_at(g, (int)g->ui.ptr_x, (int)g->ui.ptr_y) != 53; k++) ui_pad_nav(g, 0, 1); T(ui_hotspot_at(g, (int)g->ui.ptr_x, (int)g->ui.ptr_y) == 53, "5  the D-pad gets to the empty floor window with a thing chosen");
    fresh(0); room(5, &x, &y, &h); at(x, y, h); ui_click(g, 248, 94, 1); T(g->ui.prompt == 4, "6  a click below the middle of the monitor uses the room");
    fresh(0); room(9, &x, &y, &h); g->maze.cell[y][x] |= 0x800; at(x, y, h % 4 + 1); game_room_activate(g); T(g->ui.view_mode == 3, "7  the keypad of a locked store comes up in the dark and from any side");
    fresh(0); corridor(&x, &y, 3); at(x, y, 2); lay(x, y, 0x29); g->inv[0] = 0x2A; click_hs(g, 17, 1); click_hs(g, 17, 1); T(!g->inv[0] && thing(x, y) != 0x29 && thing(x, y) != 0, "8  the key opens a box on the floor (%s)", item_name(thing(x, y)));
    fresh(0); g->inv[0] = 0x29; click_hs(g, 17, 1); click_hs(g, 17, 1); T(strstr(g->ui.msg, "KEY NEEDED") != NULL, "8  a locked box says: %s", g->ui.msg);
    fresh(24); corridor(&x, &y, 3); at(x, y, 2); robot(0, 8, x + 1, y, 60); g->inv[0] = 0x20; ticks(1); click_hs(g, 17, 1); click_hs(g, 17, 1); T(!g->robots[0].alive && g->gar_state == 1, "9  the bola bomb can finish Gar");
    fresh(0); g->inv[0] = 0x1F; g->fl.robots_left = 0; click_hs(g, 17, 1); click_hs(g, 17, 1); ui_answer(g, 1); T(g->inv[0] == 0x1F, "11 the sphere is kept when nobody is there: %s", g->ui.msg);
    fresh(0); corridor(&x, &y, 3); at(x, y, 2); lay(x, y, 0x1F); robot(0, 14, x + 2, y, 20); click_hs(g, 53, 1); click_hs(g, 53, 1); ui_answer(g, 1); T(!g->robots[0].alive && thing(x, y) != 0x1F, "11 used from the floor it is used up");
    fresh(0); room(11, &x, &y, &h); at(x, y, h); g->inv[0] = 0x34; g->fl.robots_left = 0; game_room_activate(g); ui_answer(g, 1); T(g->inv[0] == 0x34, "11 the security activator is kept when nobody is there");
    fresh(0); click_hs(g, 51, 1); s = g->ui.paused; g->inv[0] = 0x0F; g->pl.energy = 50; click_hs(g, 17, 1); T(s && !g->ui.paused && g->ui.sel < 0, "12 a click anywhere ends the pause and does nothing else"); click_hs(g, 51, 1); { Input u = {0}; u.use = 1; game_update(g, &u, 1 / 60.f); } T(!g->ui.paused, "12 A ends the pause");
    fresh(0); corridor(&x, &y, 3); s = 0; for (int k = 0; k < 60 && !s; k++) { at(x, y, 2); g->shield_on = 1; for (int c = 0; c < 13; c++) g->chip[c] = c == 8; g->pl.energy = 131; g->pl.damage = 0; lay(x + 1, y, 0x3F); walk(g, 1, 40); s = g->chip[8] == 2; } T(s && !g->shield_on, "13 a broken shield element switches the shield off");
    fresh(0); room(13, &x, &y, &h); lay(x, y, 0x3F); for (int c = 0; c < 13; c++) g->chip[c] = 1; g->chip[4] = 0; g->inv[0] = 5; at(x - 2 * dx[h], y - 2 * dy[h], h); walk(g, 1, 60); T((int)g->pl.x == x && (int)g->pl.y == y && g->pl.damage > 0 && !thing(x, y), "14 a mine in a room goes off");
    fresh(24); room(10, &x, &y, &h); at(x, y, h); g->gar_state = 1; g->chip[6] = 1; g->hdd[1] = g->hdd[3] = 5; game_room_activate(g); ui_answer(g, 1); { int seen[6] = {0}; for (int k = 0; k < 900; k++) { for (int b = 1; b <= 5; b++) { char t[8]; snprintf(t, sizeof t, "BLDG %d", b); if (strstr(g->ui.msg, t)) seen[b]++; } ticks(1); } T(seen[1] > 60 && seen[3] > 60 && seen[5] > 60 && !seen[2] && !seen[4], "15 the computer names every building with missing disks (pictures each: %d %d %d)", seen[1], seen[3], seen[5]); }
    fresh(0); room(8, &x, &y, &h); at(x, y, h); g->inv[0] = 0x32; int bx, by; corridor(&bx, &by, 2); g->fl.beacon_x = bx; g->fl.beacon_y = by; g->fl.beacon_dir = 2; click_hs(g, 17, 1); click_hs(g, 17, 1); T((int)g->pl.x == bx && (int)g->pl.y == by, "16 the beacon activator works out of a room");
    fresh(0); room(5, &x, &y, &h); at(x, y, h); game_room_activate(g); int c0 = g->classic; click_hs(g, 14, 1); click_hs(g, 14, 1); T(g->classic == c0 && g->ui.view_mode == 1, "17 YES clicked twice does not change the view");
    fresh(0); ui_cockpit_mode(g, 1); ui_pad_nav(g, 0, 1); g->ui.prompt = 2; ticks(2); T(ui_hotspot_at(g, (int)g->ui.ptr_x, (int)g->ui.ptr_y) == 14, "17 in cockpit mode a question puts the pointer on YES");
    fresh(0); corridor(&x, &y, 2); at(x, y, 2); g->inv[0] = 0x22; click_hs(g, 17, 1); click_hs(g, 53, 1); T(thing(x, y) == 0x21, "18 a lamp put down goes out");
    fresh(0); g->pl.energy = 66; click_hs(g, 27, 1); T(strstr(g->ui.msg, "50") != NULL, "18 the gauge tells its number: %s", g->ui.msg); g->pl.energy = 14; g->shield_on = 1; g->chip[12] = 1; click_hs(g, 7, 1); T(!g->shield_on && g->pl.energy <= 12, "18 the scanner warns and drops the shield when energy is low: %s", g->ui.msg);
    fresh(0); corridor(&x, &y, 3); at(x, y, 2); robot(0, 2, x + 1, y, 70); g->ui.weapon_on = 1; ticks(1); render_frame(g, fb); { Input in = {0}; in.fire = in.aim_set = in.aim_free_y = 1; game_update(g, &in, 1 / 60.f); } T(g->robots[0].hp < 50, "RT the trigger hits the hot spot in the middle (hp 70 -> %.0f)", g->robots[0].hp);
    /* the rooms' screens: text typed at the bottom line (0x01148), the thing on the floor hidden, Amiga pictures in their place */
    for (int a = 0; a < 2; a++) {
        const char *st = a ? "Amiga" : "DOS"; int tx = a ? 189 : 190, ty = a ? 108 : 112, fg = a ? 16 + 11 : 11, n;
        #define INK(X0, Y0, X1, Y1, C) (n = 0, ({ for (int Y = (Y0); Y <= (Y1); Y++) for (int X = (X0); X <= (X1); X++) n += g->ui.scr[Y][X] == (C); }), n)
        fresh(0); amiga_style(g, a); g->chip[5] = 1; room(12, &x, &y, &h); g->maze.cell[y][x] &= ~0x800; at(x, y, h); lay(x, y, 0x0C); game_room_activate(g); ticks(30); render_frame(g, fb);
        T(INK(tx, ty - 4, tx + 30, ty, fg) > 20 && !INK(185, 45, 312, ty - 7, fg), "19 %s: half a second after the click the first letters stand on the bottom line (%d dots)", st, INK(tx, ty - 4, tx + 30, ty, fg));
        uint32_t with = 0, without = 0; for (int p = 0; p < 1280 * 800; p++) with = with * 31 + fb[p]; lay(x, y, 0); render_frame(g, fb); for (int p = 0; p < 1280 * 800; p++) without = without * 31 + fb[p];
        T(with == without, "19 %s: the thing on the floor does not cover the text", st);
        ticks(60 * 25); int end = 0; for (int k = 0; k < g->ui.text_n; k++) end |= !strcmp(g->ui.text[k], "END"); T(!end && g->ui.view_mode == 2, "19 %s: no END on the screen", st);
        { Input in = {0}; in.use = 1; game_update(g, &in, 1 / 60.f); } T(g->ui.view_mode == 0, "19 %s: using the room again ends the text", st);
        if (!a) continue;
        { int same = 1; fresh(0); amiga_style(g, 1); room(5, &x, &y, &h); at(x, y, h); game_room_activate(g); ui_answer(g, 1); ticks(2); render_frame(g, fb); for (int Y = 41; Y <= 116; Y++) for (int X = 184; X <= 313; X++) if (X < 290 || X > 304) same &= g->ui.scr[Y][X] == g->ui.closeup_ami.px[(76 + Y - 41) * 320 + 144 + X - 184]; T(same, "20 the Amiga pictures fill the monitor from its left edge"); }
        ui_click(g, 297, 54 + 22, 1); T(g->floor == 2, "20 Amiga: floor button 3 at its place (now floor %d)", g->floor + 1);
        fresh(0); amiga_style(g, 1); room(9, &x, &y, &h); at(x, y, h); game_room_activate(g); ui_click(g, 241, 66, 1); ui_click(g, 263, 88, 1); ui_click(g, 241, 99, 1); T(!strcmp(g->ui.keypad, "730"), "20 Amiga: the keys at their place (%s)", g->ui.keypad);
    }
#ifndef OLD_SOURCES
    fresh(24); g->gar_state = 3; room(8, &x, &y, &h); g->maze.cell[y][x] &= ~0x800; at(x, y, h); game_room_activate(g); { int t = 0; while (t < 60 * 60 && g->ui.text_done < g->ui.text_n) { ticks(1); t++; } T(g->end_state == 3 && t > 600 && t < 60 * 30, "19 UPLOADING ... is typed to its last line before the end (%.0f s)", t / 60.); }
#endif
    /* open storage room: a thing put into cubicle i changes the picture there and nowhere else, and "there" is an opening of the shelf */
    for (int m = 0; m < 4; m++) {
        static uint8_t rt[64 * 38]; static uint32_t was[1280 * 800]; int bad = 0, wrong = 0;
        fresh(0); amiga_style(g, m & 1); game_set_classic(g, m >> 1); room(9, &x, &y, &h); g->maze.cell[y][x] &= ~0x800; lay(x, y, 0); at(x, y, h);
        for (int i = 0; i < 64 * 38; i++) rt[i] = game_room_tex(g, 9)->px[i];
        for (int i = 0; i < 6; i++) for (int Y = 0; Y < 8; Y++) for (int X = 0; X < 10; X++) { uint8_t c = rt[(8 + 14 * (i / 3) + Y) * 64 + 10 + 17 * (i % 3) + X]; int q = 0; for (int k = 0; k < 80; k++) q |= c == rt[(8 + k / 10) * 64 + 10 + k % 10]; wrong += !q; }        /* the force field: the same colours in every opening */
        g->storage_open[0] = 1; memset(g->fl.slots, 0, sizeof g->fl.slots); g->ui.view_mode = 4; g->time = 0;
        int k = m >> 1 ? 1 : 2, X0 = m >> 1 ? 217 : 185, Y0 = m >> 1 ? 60 : 41;
        for (int i = 0; i < 6; i++) {
            memset(g->fl.slots, 0, sizeof g->fl.slots); render_frame(g, fb); memcpy(was, fb, sizeof was); g->fl.slots[i] = 0x0D; render_frame(g, fb); int in = 0, out = 0;
            for (int Y = 0; Y < 200; Y++) for (int X = 0; X < 320; X++) if (fb[(Y * 4 + 1) * 1280 + X * 4 + 1] != was[(Y * 4 + 1) * 1280 + X * 4 + 1]) { int u = (X - X0) / k - 10 - 17 * (i % 3), v = (Y - Y0) / k - 8 - 14 * (i / 3); if (u >= 0 && u < 10 && v >= 0 && v < 8) in++; else out++; }
            bad += in < 15 * k * k || out;
        }
        if (m >> 1) { render_frame(g, fb); memcpy(was, fb, sizeof was); g->ui.view_mode = 0; render_frame(g, fb); wrong += memcmp(was, fb, sizeof was) != 0; }      /* the classic view stays as it is */
        T(!bad && !wrong, "21 %s, %s: things lie in the openings of the shelf (%d of 6 wrong, picture %s)", m & 1 ? "Amiga" : "DOS", m >> 1 ? "classic" : "3D", bad, wrong ? "WRONG" : "right");
    }
    fresh(24); game_set_classic(g, 1); room(10, &x, &y, &h); g->maze.cell[y][x] &= ~0x800; at(x, y, h); { int n[2]; for (int s2 = 0; s2 < 2; s2++) { g->gar_state = s2 ? 3 : 1; render_frame(g, fb); n[s2] = 0; static const int col[5] = { 6, 0xB, 7, 0xD, 0xF }; for (int b = 0; b < 5; b++) for (int Y = 69; Y <= 83; Y++) for (int X = 0; X < 2; X++) n[s2] += (fb[(Y * 4 + 1) * 1280 + (242 + 3 * b + X) * 4 + 1] & 0xFFFFFF) == (ega_rgb[col[b]] & 0xFFFFFF); } T(n[1] == 150 && n[0] < 75, "22 five bars on the computer's screen once the disks are uploaded (%d dots before, %d after)", n[0], n[1]); }
    fprintf(stderr, "rules test: %d failures\n", fails); return fails != 0;
}
