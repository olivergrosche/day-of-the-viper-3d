/* Day of the Viper 3D – desktop front end: SDL2 window, input mapping, main loop.
 *
 * The original screen (MAINSCRN) with the 3D view in the RIGHT MONITOR; panels work like the original
 * (left click = button, right click = identify), plus shooter controls:
 *   Gamepad : two modes. Action: left stick walk/strafe, right stick turn, RT fire, A use, B weapon,
 *             X scanner, Y plotter, Back disk menu, Start pause, left stick click DOS/Amiga style.
 *             Cockpit (LB or D-pad): D-pad / left stick step through the cockpit elements (blinking frame),
 *             right stick free pointer, A click, X name, RT fires at the pointer, B or LB back to action.
 *   PC      : WASD move/strafe, Q/E or arrows turn, right button drag = look, right click = identify,
 *             left click = button / fire at the crosshair (weapon on: F), Ctrl fire at the centre,
 *             M plotter, P pause, F11 or Alt+Enter fullscreen, Tab, F9 or the BLDG# box DOS/Amiga graphics and sound,
 *             V (pad: right stick click, or the compass box) classic view (all remembered), Esc quit;
 *             PgUp/PgDn floor only with VIPER_DEV set (development aid)
 *
 * Data: the "Game" folder next to the exe; on the first start the player's game folder, a ZIP of it and the
 *       Amiga floppy image (.adf) are imported from the exe's folder (import.c).
 * Options: --data DIR   original game folder (dayviper)
 *          --import DIR|ZIP|ADF  import into Game;  --check  what is there
 *          --nopad      ignore gamepads (silent tests)
 *          --shot F.bmp --floor N --pos X,Y,ANGLEDEG   render one frame without a window
 *          --gendump MAZE SEED / --findseed FILE.SAV MAZE SKIP   generator checks (gentest.c)
 *          --paneltest OUT.bmp SAVEFILE   click through the panels headless and report
 */
#include "viper.h"
#include <dirent.h>
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static uint32_t fb[SCR_W * SCR_H];

/* the data folder: "Game" next to the exe (Quiver copies the player's files there), else the
 * development paths; without any data the "Game" folder (the import fills it) */
static const char *game_dir(void)
{
    static char buf[600];
    if (!buf[0]) { char *base = SDL_GetBasePath(); snprintf(buf, sizeof buf, "%sGame", base ? base : ""); SDL_free(base); }
    return buf;
}
static const char *find_data(const char *arg)
{
    static char buf[600];
    const char *cands[] = { "Game", "game", "data", "../orig/game/dayviper", "../../orig/game/dayviper",
                            "../../../orig/game/dayviper", NULL };
    if (arg) return arg;
    char *base = SDL_GetBasePath();
    for (int i = 0; cands[i]; i++) {
        snprintf(buf, sizeof buf, "%s%s", base ? base : "", cands[i]);
        if (import_data_ok(buf)) { SDL_free(base); return buf; }
        if (import_data_ok(cands[i])) { SDL_free(base); return cands[i]; }
    }
    SDL_free(base);
    return game_dir();
}

/* no data yet: look for the player's copy next to the exe (folder, ZIP, Amiga image) and import it */
static int auto_import(void)
{
    char *base = SDL_GetBasePath(), log[2048];
    int r = import_from(base ? base : ".", game_dir(), 3, log, sizeof log);
    SDL_free(base);
    if (log[0]) printf("[viper] imported:\n%s", log);
    return r;
}

static const char *missing_text(void)
{
    static char t[1400];
    snprintf(t, sizeof t,
             "Day of the Viper 3D needs your own copy of the original DOS game (Accolade, 1989).\n\n"
             "Put the game folder (the one with VIPER.EXE, PICS, MAZES, GUARDS ...) or a ZIP of it into this folder:\n\n"
             "%s\n\n"
             "For the Amiga style (Tab) also put the Amiga disk image (.adf) there.\n"
             "Then start the game again.", game_dir());
    return t;
}

static float axis(SDL_GameController *c, SDL_GameControllerAxis a)
{
    float v = SDL_GameControllerGetAxis(c, a) / 32767.0f;
    const float dead = 0.18f;
    if (fabsf(v) < dead) return 0;
    v = (fabsf(v) - dead) / (1 - dead) * (v < 0 ? -1 : 1);
    return v * fabsf(v);                    /* quadratic response for fine aiming */
}

static void click_hs(Game *g, int h, int button)
{
    Hotspot *b = &g->ui.hs[h];
    ui_click(g, (b->x0 + b->x1) / 2, (b->y0 + b->y1) / 2, button);
    ui_release(g);
}

/* --paneltest OUT.bmp: click through the panels without a window and report the results */
static int panel_test(Game *g, const char *out, const char *savefile)
{
    int fails = 0;
#define CHECK(cond, ...) do { int ok_ = (cond); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); \
                              printf("\n"); fails += !ok_; } while (0)
    snprintf(g->savepath, sizeof g->savepath, "%s", savefile);
    g->inv[0] = 0x0B; g->inv[1] = 0x11; g->inv[2] = 0x4F;
    g->pl.energy = 50;
    click_hs(g, 17, 1); click_hs(g, 17, 1);                    /* double click: blue crystal */
    CHECK(g->pl.energy >= 56 && g->pl.energy <= 61 && g->inv[0] == 0, "blue crystal: energy 50 -> %.0f, box empty", g->pl.energy);
    click_hs(g, 18, 1); click_hs(g, 18, 1);                    /* green disruptor */
    CHECK(g->weapon_level == 2 && g->inv[1] == 0x10, "green disruptor installed, box holds the blue one (%02X)", g->inv[1]);
    click_hs(g, 19, 1); click_hs(g, 19, 1);                    /* disk controller chip */
    CHECK(g->chip[10] == 1 && g->inv[2] == 0 && g->ui.lmode == 3, "disk controller chip installed, circuit board shown");
    click_hs(g, 18, 1); click_hs(g, 22, 1);                    /* move box 2 -> box 6 */
    CHECK(g->inv[1] == 0 && g->inv[5] == 0x10, "moved the blue disruptor to box 6");
    click_hs(g, 22, 3);
    CHECK(!strncmp(g->ui.msg, item_name(0x10), strlen(item_name(0x10))), "identify box 6: %s", g->ui.msg);
    click_hs(g, 11, 1);
    CHECK(!g->style_req, "FLOOR box: no style switch");
    click_hs(g, 10, 1);
    CHECK(g->style_req, "BLDG# box asks for the DOS/Amiga switch");
    g->style_req = 0; g->ui.prompt = 1;
    click_hs(g, 10, 1);
    CHECK(!g->style_req && g->ui.prompt == 1, "no style switch while a question is open");
    g->ui.prompt = 0;
    click_hs(g, 6, 1);
    CHECK(g->ui.lmode == 1, "plotter button -> plotter (lmode %d)", g->ui.lmode);
    click_hs(g, 4, 1);
    CHECK(g->ui.weapon_on, "weapon armed: %s", g->ui.msg);
    click_hs(g, 8, 1); click_hs(g, 32, 1);                     /* disk menu, SAVE */
    CHECK(g->ui.lmode == 2 && g->ui.prompt == 2, "disk menu SAVE asks: %s", g->ui.msg);
    click_hs(g, 14, 1);                                        /* YES (heading box) */
    CHECK(g->ui.prompt == 0 && !strncmp(g->ui.msg, exe_str(EXE_DS + 0x6D52), 10), "answer YES: %s", g->ui.msg);
    float e = g->pl.energy;
    g->pl.energy = 1; g->inv[9] = 0x0F;
    click_hs(g, 31, 1); click_hs(g, 14, 1);                    /* LOAD, YES */
    CHECK(g->pl.energy == e && g->inv[9] == 0 && g->inv[5] == 0x10, "LOAD restores energy %.0f and boxes", g->pl.energy);
    click_hs(g, 33, 1); click_hs(g, 48, 1);                    /* QUIT, NO */
    CHECK(!g->quit && !strncmp(g->ui.msg, exe_str(EXE_DS + 0x6D91), 10), "QUIT -> NO: %s", g->ui.msg);
    /* final picture: circuit board, items in the boxes, a crystal on the floor under the Viper */
    g->inv[0] = 0x0E; g->inv[3] = 0x22; g->inv[7] = 0x2F;
    g->maze.cell[(int)g->pl.y][(int)g->pl.x] = (uint16_t)((g->maze.cell[(int)g->pl.y][(int)g->pl.x] & ~0x7F0) | 0x0C << 4);
    click_hs(g, 9, 1);                                         /* circuit board */
    click_hs(g, 53, 1);                                        /* select the floor object */
    g->ui.ptr_x = 230; g->ui.ptr_y = 70;
    ui_update(g, 1.0f);
    render_frame(g, fb);
    SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(fb, SCR_W, SCR_H, 32, SCR_W * 4, SDL_PIXELFORMAT_RGB888);
    int ok = SDL_SaveBMP(sf, out) == 0;
    SDL_FreeSurface(sf);
    printf("%s %s, %d failures\n", ok ? "wrote" : "FAILED", out, fails);
    return ok && !fails ? 1 : -1;
#undef CHECK
}

static void save_fb(const char *path)
{
    SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(fb, SCR_W, SCR_H, 32, SCR_W * 4, SDL_PIXELFORMAT_RGB888);
    SDL_SaveBMP(sf, path);
    SDL_FreeSurface(sf);
}

static void walk(Game *g, float move, int frames)
{
    for (int i = 0; i < frames; i++) {
        Input in = {0};
        in.move = move;
        game_update(g, &in, 1.0f / 60);
    }
}

/* --plottest OUT: nothing is plotted with the plotter off, the 3x3 square around the Viper with it on */
/* port 1.1, classic view: steps of exactly one cell, quarter turns, walls bump, robots block, hall page flips */
static int classic_test(Game *g, const char *out)
{
    int fails = 0;
#define CHECK(cond, ...) do { int ok_ = (cond); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); \
                              printf("\n"); fails += !ok_; } while (0)
    game_load_floor(g, 0);
    for (int i = 0; i < MAX_ROBOTS; i++) g->robots[i].alive = 0;
    g->pl.x += 0.3f; g->pl.a += 0.4f;
    game_set_classic(g, 1);
    float fx = g->pl.x - (int)g->pl.x, fa = g->pl.a / 1.5707963f;
    CHECK(fx > 0.49f && fx < 0.51f && fabsf(fa - roundf(fa)) < 1e-3f, "snapped to the cell centre and a quarter heading");
    /* find a heading with a free cell ahead */
    static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
    Input none = {0}, turn = {0}, fwd = {0};
    turn.turn_rate = 1; fwd.move = 1;
    int h0 = ui_heading(g);
    game_update(g, &turn, 1.0f / 60); game_update(g, &none, 1.0f / 60);
    CHECK(ui_heading(g) == h0 % 4 + 1, "one press turns a quarter right (%d -> %d)", h0, ui_heading(g));
    int tries = 0;
    while (tries++ < 4) {
        int h = ui_heading(g), nx = (int)g->pl.x + dx[h], ny = (int)g->pl.y + dy[h];
        if ((g->maze.cell[ny][nx] & 15) == 2) break;
        game_update(g, &turn, 1.0f / 60); game_update(g, &none, 1.0f / 60);
    }
    int cx = (int)g->pl.x, cy = (int)g->pl.y, h = ui_heading(g), page = g->hall_page;
    game_update(g, &fwd, 1.0f / 60);
    CHECK((int)g->pl.x == cx + dx[h] && (int)g->pl.y == cy + dy[h], "one press = one cell (%d,%d -> %d,%d)", cx, cy, (int)g->pl.x, (int)g->pl.y);
    CHECK(g->hall_page != page, "the HALL page flips with the step");
    for (int i = 0; i < 10; i++) game_update(g, &fwd, 1.0f / 60);
    CHECK((int)g->pl.x == cx + dx[h] && (int)g->pl.y == cy + dy[h], "held: no second step before the repeat time");
    game_update(g, &none, 1.0f / 60);
    /* walk until a wall: the position stays on cell centres */
    for (int i = 0; i < 40; i++) { game_update(g, &fwd, 1.0f / 60); game_update(g, &none, 1.0f / 60); }
    float ox = g->pl.x - (int)g->pl.x, oy = g->pl.y - (int)g->pl.y;
    CHECK(ox > 0.49f && ox < 0.51f && oy > 0.49f && oy < 0.51f, "still on a cell centre after walking into a wall");
    int nx = (int)g->pl.x + dx[ui_heading(g)], ny = (int)g->pl.y + dy[ui_heading(g)];
    CHECK((g->maze.cell[ny][nx] & 15) != 2, "stopped in front of a wall/door (cell type %d)", g->maze.cell[ny][nx] & 15);
    /* a robot in the cell ahead blocks: turn back, put one there */
    game_update(g, &turn, 1.0f / 60); game_update(g, &none, 1.0f / 60);
    game_update(g, &turn, 1.0f / 60); game_update(g, &none, 1.0f / 60);
    h = ui_heading(g); cx = (int)g->pl.x; cy = (int)g->pl.y;
    g->robots[0].alive = 1; g->robots[0].cx = cx + dx[h]; g->robots[0].cy = cy + dy[h];
    g->robots[0].x = g->robots[0].cx + 0.5f; g->robots[0].y = g->robots[0].cy + 0.5f;
    game_update(g, &fwd, 1.0f / 60);
    CHECK((int)g->pl.x == cx && (int)g->pl.y == cy, "a robot in the cell ahead blocks the step");
    render_frame(g, fb);
    CHECK(g->spr_n == 1 && g->spr[0].frame >= 2, "the robot ahead is drawn as a near frame (aimable)");
    if (g->spr_n == 1) {                       /* fire at the middle of its picture: the hit lands */
        g->chip[11] = 1; g->ui.weapon_on = 1; g->pl.energy = 200; g->pl.weapon_temp = 0;
        float hp0 = g->robots[0].hp = 500;
        Input shot = {0};
        shot.fire = 1; shot.aim_set = 1;
        shot.aim_x = (g->spr[0].x0 + g->spr[0].x1) * 0.5f / (VIEW_W * UI_SCALE) * 2 - 1;
        shot.aim_y = (g->spr[0].y0 + g->spr[0].y1) * 0.5f / (VIEW_H * UI_SCALE) * 2 - 1;
        g->pl.fire_cd = 0;
        game_update(g, &shot, 1.0f / 60);
        CHECK(g->robots[0].hp < hp0, "a shot at the drawn robot hits it (hp %.0f -> %.0f)", hp0, g->robots[0].hp);
    }
    render_frame(g, fb);
    if (out) save_fb(out);
    printf("classic test: %d failures\n", fails);
    return 1;
#undef CHECK
}

static int plot_test(Game *g, const char *out)
{
    int fails = 0;
#define CHECK(cond, ...) do { int ok_ = (cond); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); \
                              printf("\n"); fails += !ok_; } while (0)
    game_load_floor(g, 0);
    memset(g->maze.seen, 0, sizeof g->maze.seen);
    CHECK(g->ui.lmode == 1, "plotter shown at the start of a new game");
    g->ui.lmode = 0;
    walk(g, 1, 60);
    int n0 = 0, n1 = 0;
    for (int y = 0; y < MAZE_H; y++) for (int x = 0; x < MAZE_W; x++) n0 += g->maze.seen[y][x];
    CHECK(n0 == 0, "plotter off: nothing plotted (%d)", n0);
    click_hs(g, 6, 1);                                   /* plotter button */
    for (int k = 0; k < 6; k++) {
        walk(g, 1, 60);
        Input in = {0}; in.turn = 1.5708f;
        if (maze_solid(&g->maze, (int)(g->pl.x + cosf(g->pl.a) * 0.7f), (int)(g->pl.y + sinf(g->pl.a) * 0.7f)))
            game_update(g, &in, 1.0f / 60);
    }
    for (int y = 0; y < MAZE_H; y++) for (int x = 0; x < MAZE_W; x++) n1 += g->maze.seen[y][x];
    CHECK(g->ui.lmode == 1 && n1 >= 9, "plotter on: %d cells plotted while walking", n1);
    {                                                    /* walking over an object picks it up */
        int x = -1, y = -1;
        for (int yy = 1; yy < MAZE_H - 1 && x < 0; yy++)
            for (int xx = 1; xx < MAZE_W - 2 && x < 0; xx++)
                if ((g->maze.cell[yy][xx] & 15) == 2 && (g->maze.cell[yy][xx + 1] & 15) == 2 &&
                    !(g->maze.cell[yy][xx + 1] & 0x800) && !((g->maze.cell[yy][xx + 1] >> 4) & 0x7F)) { x = xx; y = yy; }
        memset(g->inv, 0, sizeof g->inv);
        g->maze.cell[y][x + 1] |= 0x0B << 4;              /* BLUE ENERGY CRYSTAL */
        g->pl.x = x + 0.5f; g->pl.y = y + 0.5f; g->pl.a = 0;
        g->last_cx = x; g->last_cy = y;
        walk(g, 1, 40);
        CHECK(g->inv[0] == 0x0B && !((g->maze.cell[y][x + 1] >> 4) & 0x7F), "walked over a crystal: box 1 = %02X", g->inv[0]);
    }
    {                                                    /* D-pad: pointer jumps between clickable things */
        Ui *u = &g->ui;
        u->ptr_x = (u->hs[17].x0 + u->hs[17].x1) / 2.0f; u->ptr_y = (u->hs[17].y0 + u->hs[17].y1) / 2.0f;
        int seq = 0;
        for (int k = 0; k < 9; k++) {
            ui_pad_nav(g, 1, 0);
            seq += ui_hotspot_at(g, (int)u->ptr_x, (int)u->ptr_y) == 18 + k;
        }
        u->ptr_x = 160; u->ptr_y = 100;
        int seen[64] = {0}, kinds = 0;
        static const int dirs[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
        for (int k = 0; k < 200; k++) {                  /* a walk over the panel reaches many hotspots */
            ui_pad_nav(g, dirs[(k / 3 + k / 7) % 4][0], dirs[(k / 3 + k / 7) % 4][1]);
            int h = ui_hotspot_at(g, (int)u->ptr_x, (int)u->ptr_y);
            if (h >= 0 && h < 64 && !seen[h]) { seen[h] = 1; kinds++; }
        }
        CHECK(seq == 9 && kinds >= 15, "D-pad: right from box 1 visits boxes 2-10 (%d/9), panel walk reaches %d hotspots", seq, kinds);
        ui_cockpit_mode(g, 0);
        u->ptr_x = VIEW_X0 + 10; u->ptr_y = VIEW_Y0 + 10;
        ui_cockpit_mode(g, 1);                           /* cockpit mode: frame on the nearest element */
        for (int k = 0; k < 30; k++) ui_cockpit_sticks(g, k < 2 ? 1.0f : 0, 0, 0, 0, 1.0f / 60);
        CHECK(u->pad_nav && u->nav_x1 > u->nav_x0, "cockpit mode: element framed (%d,%d)-(%d,%d)", u->nav_x0, u->nav_y0, u->nav_x1, u->nav_y1);
    }
    {                                                    /* gyroscope trap: spins, slides backward, energy -2 */
        int x = -1, y = -1;
        for (int yy = 1; yy < MAZE_H - 1 && x < 0; yy++)
            for (int xx = 2; xx < MAZE_W - 2 && x < 0; xx++)
                if ((g->maze.cell[yy][xx] & 15) == 2 && (g->maze.cell[yy][xx - 1] & 15) == 2 &&
                    (g->maze.cell[yy][xx + 1] & 15) == 2 && !((g->maze.cell[yy][xx + 1] >> 4) & 0x7F)) { x = xx; y = yy; }
        memset(g->robots, 0, sizeof g->robots);
        g->chip[0] = 2;                                  /* gyroscopic stabilizer damaged: no protection */
        g->maze.cell[y][x + 1] = (uint16_t)((g->maze.cell[y][x + 1] & ~0x7F0) | 0x3B << 4);
        g->pl.x = x + 0.5f; g->pl.y = y + 0.5f; g->pl.a = 0; g->last_cx = x; g->last_cy = y;
        float e0 = g->pl.energy;
        int spun = 0;
        for (int f = 0; f < 600; f++) {
            Input in = {0}; in.move = g->gyro_phase ? 0 : (f < 30 ? 1 : 0);
            game_update(g, &in, 1.0f / 60);
            spun |= g->gyro_phase == 1;
            if (f > 40 && !g->gyro_phase) break;
        }
        CHECK(spun && !g->gyro_phase && g->pl.energy <= e0 - 2 && !((g->maze.cell[y][x + 1] >> 4) & 0x7F),
              "gyroscope trap: spun, slid to (%d,%d), energy %.0f -> %.0f", (int)g->pl.x, (int)g->pl.y, e0, g->pl.energy);
        g->chip[0] = 1;
    }
    g->time = 0.3f;
    ui_update(g, 1.0f);
    render_frame(g, fb);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(fb, SCR_W, SCR_H, 32, SCR_W * 4, SDL_PIXELFORMAT_RGB888);
    SDL_SaveBMP(s, out);
    SDL_FreeSurface(s);
    printf("%d failures\n", fails);
    return fails ? -1 : 1;
}
#undef CHECK

/* --roomtest PREFIX: doors, access cards, turbolift (seed 2783: floor 1 turbolift at (27,1), door (27,2)) */
static int room_test(Game *g, const char *prefix)
{
    int fails = 0;
    char out[600];
#define CHECK(cond, ...) do { int ok_ = (cond); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); \
                              printf("\n"); fails += !ok_; } while (0)

    g->pl.x = 27.5f; g->pl.y = 3.5f; g->pl.a = -1.5707963f;      /* below the door, facing north */
    g->last_cx = 27; g->last_cy = 3;                            /* placed there: no trap trigger (a gyroscope lies there) */
    walk(g, 1, 90);
    CHECK((int)g->pl.y == 3 && !strncmp(g->ui.msg, "ACCESS DENIED", 13), "no card: stays at y %.2f, %s", g->pl.y, g->ui.msg);
    g->inv[0] = 1;                                              /* BLUE ACCESS CARD */
    walk(g, 1, 90);
    CHECK((int)g->pl.y == 1 && game_room_type(g) == 5, "blue card: through the door into the turbolift (%d,%d) type %d",
          (int)g->pl.x, (int)g->pl.y, game_room_type(g));
    g->pl.y = 1.5f;
    ui_update(g, 1.0f);
    render_frame(g, fb);
    snprintf(out, sizeof out, "%s_lift_room.bmp", prefix); save_fb(out);
    Input use = {0}; use.use = 1;
    game_update(g, &use, 1.0f / 60);
    CHECK(g->ui.prompt == 4, "use: %s", g->ui.msg);
    ui_update(g, 0.3f); render_frame(g, fb);                    /* the lift doors have opened */
    snprintf(out, sizeof out, "%s_lift_doors.bmp", prefix); save_fb(out);
    ui_click(g, 160, 53, 1);                                    /* NO box (the coordinates box) */
    for (int k = 0; k < 10; k++) game_update(g, &(Input){0}, 1.0f / 60);
    CHECK(g->ui.prompt == 0 && g->ui.view_mode == 0, "NO: no question, no floor panel (prompt %d, view %d, %s)",
          g->ui.prompt, g->ui.view_mode, g->ui.msg);
    game_update(g, &use, 1.0f / 60);
    ui_answer(g, 1);
    CHECK(g->ui.view_mode == 1, "YES: floor buttons shown");
    ui_update(g, 1.0f);
    render_frame(g, fb);
    snprintf(out, sizeof out, "%s_lift_panel.bmp", prefix); save_fb(out);
    ui_lift_choose(g, 2);
    CHECK(g->floor == 2 && g->fl.floor == 3 && game_room_type(g) == 5, "floor 3: maze %d, in its turbolift (%d,%d), %s",
          g->floor, (int)g->pl.x, (int)g->pl.y, g->ui.msg);
    ui_lift_choose(g, 0);
    CHECK(g->floor == 0 && (int)g->pl.x == 27 && (int)g->pl.y == 1, "back to floor 1: in the turbolift we left (%d,%d)",
          (int)g->pl.x, (int)g->pl.y);
    /* storage room: find one with its door, stand inside facing the back wall */
    int sx = -1, sy = -1, dxs = 0, dys = 0;
    for (int y = 0; y < MAZE_H && sx < 0; y++)
        for (int x = 0; x < MAZE_W && sx < 0; x++)
            if ((g->maze.cell[y][x] & 15) == 9) {
                static const int ddx[4] = { 1, -1, 0, 0 }, ddy[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; k++)
                    if ((g->maze.cell[y + ddy[k]][x + ddx[k]] & 15) == 3) { sx = x; sy = y; dxs = ddx[k]; dys = ddy[k]; }
            }
    CHECK(sx >= 0, "storage room at (%d,%d), door side (%d,%d)", sx, sy, dxs, dys);
    if (sx >= 0) {
        g->inv[1] = 0x2C;                                       /* COMBINATION */
        click_hs(g, 18, 1); click_hs(g, 18, 1);
        CHECK(g->combo_n == 1 && g->ui.lmode == 4 && g->note_n == 1, "note used: %s, recorder shows %s / %s",
              g->combo[0], g->notes[0][0], g->notes[0][1]);
        g->pl.x = sx + 0.5f; g->pl.y = sy + 0.5f;
        g->pl.a = atan2f((float)-dys, (float)-dxs);             /* face away from the door */
        Input use = {0}; use.use = 1;
        game_update(g, &use, 1.0f / 60);
        CHECK(g->ui.view_mode == 3, "storage locked: keypad shown");
        ui_update(g, 1.0f); render_frame(g, fb);
        snprintf(out, sizeof out, "%s_keypad.bmp", prefix); save_fb(out);
        for (const char *c = g->combo[0]; *c; c++) ui_keypad_key(g, *c);
        ui_keypad_key(g, '\r');
        CHECK(g->ui.view_mode == 4 && g->storage_open[0], "combination accepted: %s", g->ui.msg);
        g->inv[2] = 0x0D;                                       /* YELLOW ENERGY CRYSTAL -> empty cubicle */
        int empty = -1;
        for (int i = 0; i < 6 && empty < 0; i++) if (!g->fl.slots[i]) empty = i;
        click_hs(g, 19, 1);
        long r = EXE_FAR + 0x0F56 + (empty < 0 ? 0 : empty) * 10;
        ui_click(g, (exe_u16(r) + exe_u16(r + 4)) / 2, (exe_u16(r + 2) + exe_u16(r + 6)) / 2, 1);
        CHECK(empty >= 0 && g->fl.slots[empty] == 0x0D && g->inv[2] == 0, "crystal moved into cubicle %d", empty + 1);
        ui_update(g, 1.0f); render_frame(g, fb);
        snprintf(out, sizeof out, "%s_storage.bmp", prefix); save_fb(out);
    }
    printf("%d failures\n", fails);
    return fails ? -1 : 1;
#undef CHECK
}

/* --seqshots PREFIX: play the intro and the winning end without a window, save frames */
/* --amigaintro PREFIX (with --amiga): the Amiga intro stepped at 50 Hz, stills at given ticks, clicks */
static int amiga_intro_shots(Game *g, const char *prefix, int kind)
{
    (void)g;
    if (!g_seq_amiga) { printf("no Amiga intro (floppy image missing?)\n"); return 1; }
    seq_start(kind);
    static const int at0[] = { 100, 160, 420, 600, 1000, 1300, 1500, 1800, 2100, 2300, 2700, 3200, 3600, 4400, 6000, 9000, 12000 };
    static const int at1[] = { 100, 400, 700, 1000, 1400, 1800, 2200, 2600, 3000, 3400, 3800, 4200, 4600, 5000, 5400, 5800, 6200 };
    static const int at3[] = { 2300, 2380, 2400, 2420, 2440, 2460, 2480, 2500, 2520, 2600, 2700, 99999, 99999, 99999, 99999, 99999, 99999 };
    const int *at = kind == 3 && getenv("VIPER_LATE") ? at3 : kind ? at1 : at0;
    static const int clicks0[] = { 1250, 2150 }, clicks1[] = { 99999, 99999 };
    const int *clicks = kind ? clicks1 : clicks0;
    if (kind == 1 || kind == 2) { static const int c2[] = { 99999, 99999 }; clicks = c2; }
    int k = 0, result = -1, going = 1;
    for (int t = 0; going && t <= 14000; t++) {
        int click = 0;
        for (int c = 0; c < 2; c++) if (t == clicks[c]) click = 1;
        if (kind && t == 13000) seq_answer(0);               /* endings: answer NO at the end */
        going = seq_update(1.0f / 50, click, 0, &result);
        if (k < 17 && t == at[k]) {
            seq_draw(fb);
            char out[600];
            snprintf(out, sizeof out, "%s_%05d.bmp", prefix, t); save_fb(out);
            k++;
        }
        if (!going) printf("intro finished at tick %d, result %d\n", t, result);
    }
    return 0;
}

static int seq_shots(Game *g, const char *prefix)
{
    static const struct { int kind; float at; const char *name; } shots[] = {
        { 0, 0.8f, "intro_acco_dissolve" }, { 0, 2.0f, "intro_acco" }, { 0, 3.15f, "intro_streak" },
        { 0, 6.6f, "intro_title_dissolve" }, { 0, 8.5f, "intro_title" }, { 0, 16.0f, "intro_failure" },
        { 0, 25.0f, "intro_report" }, { 0, 120.0f, "intro_briefing" },
        { 3, 1.0f, "end3_message" }, { 3, 40.0f, "end3_debrief" }, { 3, 1000.0f, "end3_theend" },
        { 1, 30.0f, "end1_text" }, { 1, 1000.0f, "end1_newgame" } };
    char out[600];
    if (!seq_init(g->datadir)) return -1;
    int kind = -1;
    float t = 0;
    for (size_t i = 0; i < sizeof shots / sizeof shots[0]; i++) {
        if (shots[i].kind != kind) { kind = shots[i].kind; seq_start(kind); t = 0; }
        int result, going = 1;
        while (t < shots[i].at && going) {
            going = seq_update(1.0f / 60, 0, 0, &result);
            t += 1.0f / 60;
            if (!going) break;
        }
        seq_draw(fb);
        snprintf(out, sizeof out, "%s_%s.bmp", prefix, shots[i].name);
        save_fb(out);
        printf("%s at %.0fs%s\n", out, t, going ? "" : " (sequence finished)");
    }
    return 1;
}

/* --combattest PREFIX: engagement, robot attacks, hot spot / body hits, overheating, pursuit */
static int combat_test(Game *g, const char *prefix)
{
    int fails = 0;
    char out[600];
#define CHECK(cond, ...) do { int ok_ = (cond); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); \
                              printf("\n"); fails += !ok_; } while (0)
    /* a robot with a free corridor cell west of it: stand there facing east */
    int ri = -1;
    for (int i = 0; i < MAX_ROBOTS && ri < 0; i++) {
        Robot *r = &g->robots[i];
        if (r->alive && (g->maze.cell[r->cy][r->cx - 1] & 15) == 2) ri = i;
    }
    CHECK(ri >= 0, "robot found");
    if (ri < 0) return -1;
    Robot *r = &g->robots[ri];
    for (int i = 0; i < MAX_ROBOTS; i++) if (i != ri) g->robots[i].alive = 0;   /* alone with it */
    g->pl.x = r->cx - 0.5f; g->pl.y = r->cy + 0.5f; g->pl.a = 0;
    Input none = {0};
    game_update(g, &none, 1.0f / 60);
    CHECK(g->engaged == ri, "engaged robot type %d (hp %.0f, attack %d)", r->type, r->hp,
          exe_u16(EXE_FAR + 0x112A + r->type * 32) & 0xFF);
    float dmg0 = g->pl.damage;
    int maxf = 0, snd = 0;
    for (int i = 0; i < 60 * 5; i++) {                                        /* 5 s: ~4 attacks */
        g->snd_req = 0;
        game_update(g, &none, 1.0f / 60);
        if (r->frame > maxf) maxf = r->frame;
        snd |= g->snd_req & 1;
    }
    CHECK(maxf > 0 && snd, "attack animation by table byte 1 = %d: frames up to %d, laser sound",
          exe_u16(EXE_FAR + 0x112A + r->type * 32 + 1) & 0xFF, maxf);
    CHECK(g->pl.damage > dmg0, "robot attacks: damage %.0f -> %.0f (shield %d)", dmg0, g->pl.damage, g->pl.shield);
    /* aim at the hot spot of near frame 0 / the body: find where the sprite is drawn */
    g->ui.weapon_on = 1;
    render_frame(g, fb);
    int si = -1;
    for (int i = 0; i < g->spr_n; i++) if (g->spr[i].robot == ri) si = i;
    CHECK(si >= 0 && g->spr[si].frame >= 2, "robot drawn with a near frame (%d)", si >= 0 ? g->spr[si].frame : -1);
    if (si >= 0) {
        int t = r->type, k = g->spr[si].frame - 2;
        const int T = (int)(EXE_FAR + 0x112A + t * 32);
        int hx0 = exe_u16(T + 8 + 4 * k) & 0xFF, hy0 = exe_u16(T + 9 + 4 * k) & 0xFF;
        int hx1 = exe_u16(T + 10 + 4 * k) & 0xFF, hy1 = exe_u16(T + 11 + 4 * k) & 0xFF;
        float sx = (g->spr[si].x1 - g->spr[si].x0) / 32.0f, sy = (g->spr[si].y1 - g->spr[si].y0) / 34.0f;
        float ax = g->spr[si].x0 + ((hx0 + hx1) / 2.0f + 0.5f) * sx, ay = g->spr[si].y0 + ((hy0 + hy1) / 2.0f + 0.5f) * sy;
        Input fire = {0};
        fire.fire = 1; fire.aim_set = 1;
        fire.aim_x = ax / (VIEW_W * UI_SCALE) * 2 - 1; fire.aim_y = ay / (VIEW_H * UI_SCALE) * 2 - 1;
        r->anim = 0;                                              /* keep near frame 0 */
        float hp0 = r->hp;
        int power = (int16_t)exe_u16(EXE_FAR + 0x86 + g->weapon_level * 6 + 2), e = exe_u16(T + 7) & 0xFF, bonus = 1;
        for (int i = 0; i < e; i++) bonus *= power;
        game_update(g, &fire, 1.0f / 60);
        CHECK(!r->alive || hp0 - r->hp == power + bonus, "hot spot hit: hp %.0f -> %.0f (power %d + %d^%d)",
              hp0, r->alive ? r->hp : 0.0f, power, power, e);
        ui_update(g, 0.0f); render_frame(g, fb);
        snprintf(out, sizeof out, "%s_hit.bmp", prefix); save_fb(out);
    }
    {                                                           /* centre fire (pad trigger) */
        memset(g->robots, 0, sizeof g->robots);
        Robot *q = &g->robots[0];
        static const float dist[2] = { 1.0f, 4.0f };
        for (int d = 0; d < 2; d++) {
            q->alive = 1; q->type = 14; q->hp = q->maxhp = 500; q->frame = 0;
            q->cx = (int)g->pl.x + (int)dist[d]; q->cy = (int)g->pl.y;
            q->x = q->cx + 0.5f; q->y = q->cy + 0.5f;
            int clear = 1;
            for (int k = 1; k <= (int)dist[d]; k++) clear &= (g->maze.cell[q->cy][(int)g->pl.x + k] & 15) >= 2;
            if (!clear) continue;
            g->pl.a = 0; g->pl.weapon_temp = 0; g->pl.fire_cd = 0;
            render_frame(g, fb);
            Input cf = {0}; cf.fire = 1; cf.aim_set = 1; cf.aim_x = 0; cf.aim_y = 0; cf.aim_free_y = 1;
            game_update(g, &cf, 1.0f / 60);
            CHECK(q->hp < 500, "centre fire hits type 14 at %.0f cell(s): hp 500 -> %.0f", dist[d], q->hp);
        }
    }
    g->pl.weapon_temp = 0;
    Input miss = {0}; miss.fire = 1; miss.aim_set = 1; miss.aim_x = -0.95f; miss.aim_y = -0.95f;
    int shots = 0;
    for (int i = 0; i < 12; i++) { g->pl.fire_cd = 0; game_update(g, &miss, 1.0f / 60); shots++; }
    CHECK(g->pl.weapon_temp > 25 && !strncmp(g->ui.msg, "WEAPON MALFUNCTION", 18), "overheated after %d shots: temp %.0f, %s",
          shots, g->pl.weapon_temp, g->ui.msg);
    printf("%d failures\n", fails);
    return fails ? -1 : 1;
#undef CHECK
}

/* --blasttest PREFIX: kill a robot at 1, 2 and 4 cells with centre fire, save the frames after the kill */
static int blast_test(Game *g, const char *prefix)
{
    char out[600];
    game_load_floor(g, 0);
    int x = -1, y = -1;
    for (int yy = 1; yy < MAZE_H - 1 && x < 0; yy++)                 /* a straight lit corridor of 6 cells */
        for (int xx = 1; xx < MAZE_W - 6 && x < 0; xx++) {
            int ok = 1;
            for (int k = 0; k <= 5; k++) ok &= (g->maze.cell[yy][xx + k] & 15) == 2 && !(g->maze.cell[yy][xx + k] & 0x800);
            if (ok) { x = xx; y = yy; }
        }
    if (x < 0) return -1;
    static const int dist[3] = { 1, 2, 4 };
    for (int d = 0; d < 3; d++) {
        memset(g->robots, 0, sizeof g->robots);
        memset(g->fx, 0, sizeof g->fx);
        Robot *r = &g->robots[0];
        r->alive = 1; r->type = 14; r->hp = r->maxhp = 1; r->cx = x + dist[d]; r->cy = y;
        r->x = r->cx + 0.5f; r->y = r->cy + 0.5f;
        g->pl.x = x + 0.5f; g->pl.y = y + 0.5f; g->pl.a = 0; g->pl.weapon_temp = 0; g->pl.fire_cd = 0;
        g->ui.weapon_on = 1; g->engaged = -1;
        render_frame(g, fb);
        Input cf = {0}; cf.fire = 1; cf.aim_set = 1; cf.aim_free_y = 1;
        game_update(g, &cf, 1.0f / 60);
        int fxon = 0;
        for (int i = 0; i < MAX_FX; i++) fxon += g->fx[i].on;
        printf("dist %d: robot %s, effects %d\n", dist[d], r->alive ? "ALIVE" : "destroyed", fxon);
        Input none = {0};
        for (int f = 0; f < 12; f++) {
            render_frame(g, fb);
            if (f == 2 || f == 6 || f == 10) { snprintf(out, sizeof out, "%s_d%d_f%d.bmp", prefix, dist[d], f); save_fb(out); }
            game_update(g, &none, 1.0f / 60);
        }
    }
    {                                                           /* hand grenade on a trap: gone + explosion */
        memset(g->robots, 0, sizeof g->robots); memset(g->fx, 0, sizeof g->fx);
        g->maze.cell[y][x + 1] = (uint16_t)((g->maze.cell[y][x + 1] & ~0x7F0) | 0x3D << 4);   /* proximity mine */
        g->pl.x = x + 0.5f; g->pl.y = y + 0.5f; g->pl.a = 0; g->snd_req = 0;
        g->use_slot = 17;
        game_use_item(g, 0x2F);
        int fxon = 0;
        for (int i = 0; i < MAX_FX; i++) fxon += g->fx[i].on;
        printf("grenade: mine %s, explosion %s, sound %s\n", ((g->maze.cell[y][x + 1] >> 4) & 0x7F) ? "STILL THERE" : "gone",
               fxon ? "yes" : "NO", (g->snd_req & (1 << SND_BLAST)) ? "yes" : "NO");
        g->maze.cell[y][x + 1] &= (uint16_t)~0x7F0;
    }
    memset(g->robots, 0, sizeof g->robots);                    /* objects on the floor: crystal, teleport trap */
    g->maze.cell[y][x + 2] = (uint16_t)((g->maze.cell[y][x + 2] & ~0x7F0) | 0x0B << 4);
    g->maze.cell[y][x + 4] = (uint16_t)((g->maze.cell[y][x + 4] & ~0x7F0) | 0x3C << 4);
    g->pl.x = x + 0.5f; g->pl.y = y + 0.5f; g->pl.a = 0;
    render_frame(g, fb);
    snprintf(out, sizeof out, "%s_objects.bmp", prefix); save_fb(out);
    return 1;
}

static int shot_mode(Game *g, int argc, char **argv)
{
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--amiga")) amiga_style(g, 1);   /* tests in the Amiga style */
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--blasttest") && i + 1 < argc) return blast_test(g, argv[i + 1]);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--combattest") && i + 1 < argc) return combat_test(g, argv[i + 1]);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--seqshots") && i + 1 < argc) return seq_shots(g, argv[i + 1]);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--amigaintro") && i + 1 < argc) return amiga_intro_shots(g, argv[i + 1], 0);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--amigaend") && i + 2 < argc) return amiga_intro_shots(g, argv[i + 2], atoi(argv[i + 1]));
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--roomtest") && i + 1 < argc) return room_test(g, argv[i + 1]);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--missiontest") && i + 1 < argc)
            {
                char how[80] = ""; for (int k = i + 2; k < argc; k++) snprintf(how + strlen(how), sizeof how - strlen(how), "%s ", argv[k]);
                return mission_main(g, g->datadir, argv[i + 1], how, fb);
            }
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--plottest") && i + 1 < argc) return plot_test(g, argv[i + 1]);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--classictest") && i + 1 < argc) return classic_test(g, argv[i + 1]);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--paneltest") && i + 2 < argc) return panel_test(g, argv[i + 1], argv[i + 2]);
    const char *out = NULL;
    int floor = 0, have_pos = 0;
    float px = 0, py = 0, pa = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--floor") && i + 1 < argc) floor = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--pos") && i + 1 < argc) {
            have_pos = sscanf(argv[++i], "%f,%f,%f", &px, &py, &pa) == 3;
        }
    }
    int bench = 0;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--bench") && i + 1 < argc) bench = atoi(argv[++i]);
    if (bench > 0) {
        /* headless soak test: walk forward, turn at walls, fire constantly; all floors */
        Uint64 t0 = SDL_GetPerformanceCounter();
        int kills = 0, deaths = 0;
        for (int f = 0; f < NUM_FLOORS; f++) {
            game_load_floor(g, f);
            for (int n = 0; n < bench; n++) {
                Input in = {0};
                in.move = 1; in.fire = 1;
                float ax = g->pl.x + cosf(g->pl.a) * 0.6f, ay = g->pl.y + sinf(g->pl.a) * 0.6f;
                if (maze_solid(&g->maze, (int)ax, (int)ay)) in.turn = 1.5708f * ((n / 97) % 2 ? 1 : -1);
                int alive0 = 0, alive1 = 0;
                for (int r = 0; r < MAX_ROBOTS; r++) alive0 += g->robots[r].alive;
                float dmg = g->pl.damage;
                game_update(g, &in, 1.0f / 60);
                for (int r = 0; r < MAX_ROBOTS; r++) alive1 += g->robots[r].alive;
                if (g->floor != f) { g->floor = f; }
                kills += alive0 > alive1 ? alive0 - alive1 : 0;
                if (g->pl.damage < dmg - 50) deaths++;
                render_frame(g, fb);
            }
        }
        double s = (double)(SDL_GetPerformanceCounter() - t0) / SDL_GetPerformanceFrequency();
        printf("bench: %d floors x %d frames in %.2fs (%.0f fps incl. logic), kills %d, deaths %d\n",
               NUM_FLOORS, bench, s, NUM_FLOORS * bench / s, kills, deaths);
        return 1;
    }
    if (!out) return 0;
    game_load_floor(g, floor);
    if (have_pos) { g->pl.x = px; g->pl.y = py; g->pl.a = pa * 3.14159265f / 180.0f; }
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--amiga")) amiga_style(g, 1);
    if (getenv("VIPER_INV")) {                    /* test stills: item codes (hex) into the holding boxes */
        const char *q = getenv("VIPER_INV");
        for (int i = 0; i < 10 && *q; i++) { g->inv[i] = (int)strtol(q, (char **)&q, 16); while (*q == ',') q++; }
    }
    if (getenv("VIPER_LMODE")) g->ui.lmode = atoi(getenv("VIPER_LMODE"));
    if (getenv("VIPER_CLASSIC")) game_set_classic(g, 1);       /* test stills: classic view */
    if (getenv("VIPER_FACE")) {                   /* test stills: stand N cells west of robot K, facing it */
        int k = 0, n = 2, seen = 0;
        sscanf(getenv("VIPER_FACE"), "%d,%d", &k, &n);
        for (int i = 0; i < MAX_ROBOTS; i++) {
            Robot *r = &g->robots[i];
            if (!r->alive) continue;
            int free = 1;
            for (int d = 1; d <= n; d++) free &= !maze_solid(&g->maze, r->cx - d, r->cy);
            if (!free || seen++ < k) continue;
            g->pl.x = r->cx - n + 0.5f; g->pl.y = r->cy + 0.5f; g->pl.a = 0;
            break;
        }
        g->ui.weapon_on = 1;
        if (g->classic) game_set_classic(g, 1);
    }
    if (getenv("VIPER_PLOTALL")) game_plot(g, 0x13, 10, 0x14);   /* test stills: the whole floor plotted */
    if (getenv("VIPER_VIEW")) {                   /* test stills: a right-monitor panel (1 lift, 2 text, 3 keypad) */
        g->ui.view_mode = atoi(getenv("VIPER_VIEW"));
        snprintf(g->ui.keypad, sizeof g->ui.keypad, "123");
        g->ui.text_n = 3;
        snprintf(g->ui.text[0], sizeof g->ui.text[0], "WELCOME TO THE");
        snprintf(g->ui.text[1], sizeof g->ui.text[1], "SLDF BASE COMPLEX");
        snprintf(g->ui.text[2], sizeof g->ui.text[2], "TEST LINE");
    }
    if (getenv("VIPER_DOOR_OPEN"))                /* test stills: all doors that far open */
        for (int y = 0; y < MAZE_H; y++)
            for (int x = 0; x < MAZE_W; x++)
                if ((g->maze.cell[y][x] & 15) == 3) g->door_amt[y][x] = (float)atof(getenv("VIPER_DOOR_OPEN"));
    for (int i = 1; i < argc; i++)            /* --robot TYPE,DIST: test robot straight ahead */
        if (!strcmp(argv[i], "--robot") && i + 1 < argc) {
            int t; float d;
            if (sscanf(argv[++i], "%d,%f", &t, &d) == 2) {
                memset(g->robots, 0, sizeof g->robots);
                Robot *r = &g->robots[0];
                r->alive = 1; r->type = t % 33; r->hp = r->maxhp = 50;
                r->x = g->pl.x + cosf(g->pl.a) * d; r->y = g->pl.y + sinf(g->pl.a) * d;
                r->anim = 0.3f;
            }
        }
    ui_update(g, 1.0f);                          /* finish the message animation for stills */
    render_frame(g, fb);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(fb, SCR_W, SCR_H, 32, SCR_W * 4,
                                                        SDL_PIXELFORMAT_RGB888);
    int ok = SDL_SaveBMP(s, out) == 0;
    SDL_FreeSurface(s);
    printf("%s %s (floor %d pos %.2f,%.2f a %.0f)\n", ok ? "wrote" : "FAILED", out, g->floor,
           g->pl.x, g->pl.y, g->pl.a * 180 / 3.14159265f);
    return ok ? 1 : -1;
}

/* fullscreen: F11 or Alt+Enter everywhere (intro, game, questions); remembered in viper3d.cfg next to the save */
static SDL_Window *g_win;
static int g_full;
static char g_cfg[600];
static void save_cfg(void);

static void set_fullscreen(int on)
{
    g_full = on;
    if (g_win) SDL_SetWindowFullscreen(g_win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    save_cfg();
}

static int g_style;                     /* graphics style: 0 DOS, 1 Amiga (F9), remembered in viper3d.cfg */
static int g_classic;                   /* port 1.1: classic view (V, right stick click, heading box), remembered */
static Game *g_game;

static void save_cfg(void)
{
    FILE *f = g_cfg[0] ? fopen(g_cfg, "w") : NULL;
    if (f) { fprintf(f, "fullscreen=%d\nstyle=%d\nclassic=%d\n", g_full, g_style, g_classic); fclose(f); }
}

static int g_style_changed, g_seq_kind = -1;
static void style_toggle(void)            /* Tab, F9 / left stick click: DOS <-> Amiga graphics and sound */
{
    if (!g_game) return;
    if (!g_game->have_amiga) { ui_message(g_game, "NO AMIGA DISK IMAGE IN THE DATA FOLDER", 0xD); return; }
    g_style = !g_style;
    g_style_changed = 1;
    amiga_style(g_game, g_style);
    ui_message(g_game, g_style ? "AMIGA GRAPHICS AND SOUND" : "DOS GRAPHICS AND SOUND", 7);
    save_cfg();
}

static void classic_toggle(void)          /* V / right stick click (the heading box does it in ui.c) */
{
    if (!g_game) return;
    game_set_classic(g_game, !g_game->classic);
    g_game->classic_changed = 1;
    ui_message(g_game, g_game->classic ? "CLASSIC VIEW: STEPS AND ORIGINAL PICTURES" : "3D VIEW", 7);
}

static int fullscreen_key(const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN && !e->key.repeat && (e->key.keysym.sym == SDLK_TAB || e->key.keysym.sym == SDLK_F9)) {
        style_toggle();                             /* Tab, F9 stays */
        return 1;
    }
    if (e->type == SDL_CONTROLLERBUTTONDOWN && e->cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSTICK) {
        style_toggle();
        return 1;
    }
    if (e->type == SDL_CONTROLLERBUTTONDOWN && e->cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK && g_seq_kind < 0) {
        classic_toggle();
        return 1;
    }
    if (e->type != SDL_KEYDOWN || e->key.repeat) return 0;
    SDL_Keycode kc = e->key.keysym.sym;
    if (kc == SDLK_F11 || ((kc == SDLK_RETURN || kc == SDLK_KP_ENTER) && (e->key.keysym.mod & KMOD_ALT))) {
        set_fullscreen(!g_full);
        return 1;
    }
    return 0;
}

/* run the intro / end sequence until it finishes: returns 0 game, 1 new game, 2 quit */
static int seq_loop(SDL_Renderer *ren, SDL_Texture *tex, SDL_GameController **pad, int nopad)
{
    Uint64 last = SDL_GetPerformanceCounter();
    snd_music_start();                              /* VIPER.MUS in the intro and the end (0x11398) */
    for (;;) {
        int skip = 0, skip_all = 0;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { snd_music_stop(); return 2; }
            if (fullscreen_key(&e)) {
                if (g_style_changed && g_seq_kind == 0) {        /* style switched in the intro: start it again */
                    g_style_changed = 0;
                    snd_music_stop(); seq_start(0); snd_music_start();
                }
                continue;
            }
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                SDL_Keycode kc = e.key.keysym.sym;
                if (kc == SDLK_ESCAPE) snd_music_toggle();         /* original: Esc toggles the music */
                else if (kc == SDLK_RETURN || kc == SDLK_KP_ENTER) skip_all = 1;
                else if (kc == SDLK_y) seq_answer(1);
                else if (kc == SDLK_n) seq_answer(0);
                else skip = 1;
            }
            if (e.type == SDL_MOUSEBUTTONDOWN) { seq_click(e.button.x / UI_SCALE, e.button.y / UI_SCALE); skip = 1; }
            if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_START) skip_all = 1;
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) snd_music_toggle();
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A) { seq_answer(1); skip = 1; }
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) { seq_answer(0); skip = 1; }
            }
            if (e.type == SDL_CONTROLLERDEVICEADDED && !*pad && !nopad) *pad = SDL_GameControllerOpen(e.cdevice.which);
        }
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last) / SDL_GetPerformanceFrequency();
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        int result = 0;
        int going = seq_update(dt, skip, skip_all, &result);
        seq_draw(fb);
        SDL_UpdateTexture(tex, NULL, fb, SCR_W * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
        if (!going) { snd_music_stop(); return result; }
    }
}

int main(int argc, char **argv)
{
    const char *data_arg = NULL;
    int nopad = 0, want_shot = 0, smoke = 0, nointro = 0, mute = getenv("VIPER_MUTE") != NULL;
    const char *smoke_out = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) data_arg = argv[++i];
        else if (!strcmp(argv[i], "--nopad")) nopad = 1;
        else if (!strcmp(argv[i], "--nointro")) nointro = 1;
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (!strcmp(argv[i], "--smoke") && i + 2 < argc) {
            /* hidden window, real renderer path, scripted input, no gamepad; read back + save */
            smoke = atoi(argv[++i]); smoke_out = argv[++i]; nopad = 1;
        }
        else if (!strcmp(argv[i], "--shot") || !strcmp(argv[i], "--bench") || !strcmp(argv[i], "--paneltest") ||
                 !strcmp(argv[i], "--roomtest") || !strcmp(argv[i], "--seqshots") || !strcmp(argv[i], "--amigaintro") || !strcmp(argv[i], "--amigaend") ||
                 !strcmp(argv[i], "--combattest") || !strcmp(argv[i], "--plottest") || !strcmp(argv[i], "--blasttest") ||
                 !strcmp(argv[i], "--classictest") || !strcmp(argv[i], "--missiontest"))
            want_shot = 1;
    }
    static Game game;
    Game *g = &game;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--import") && i + 1 < argc) {   /* bring a folder / ZIP / .adf into Game */
            char log[2048];
            int r = import_from(argv[i + 1], game_dir(), 4, log, sizeof log);
            printf("%s", log);
            printf("DOS game: %s, Amiga image: %s (in %s)\n", r & 1 ? "yes" : "NO", r & 2 ? "yes" : "no", game_dir());
            return r & 1 ? 0 : 1;
        }
        if (!strcmp(argv[i], "--check")) {                    /* what is there, nothing changed */
            const char *d = find_data(data_arg);
            int dos = import_data_ok(d), ex = dos && exe_load(d), ami = 0;
            DIR *dd = opendir(d);
            if (dd) {
                struct dirent *e;
                while ((e = readdir(dd))) {
                    size_t n = strlen(e->d_name);
                    char p[1200];
                    snprintf(p, sizeof p, "%s/%s", d, e->d_name);
                    if (n > 4 && !strcasecmp(e->d_name + n - 4, ".adf") && import_is_viper_adf(p)) ami = 1;
                }
                closedir(dd);
            }
            printf("data folder:  %s\nDOS game:     %s\nprogram:      %s\nAmiga image:  %s\n", d,
                   dos ? "found" : "MISSING", ex ? "recognised" : (dos ? "NOT recognised (unknown version)" : "-"),
                   ami ? "found (Amiga style available)" : "not found (optional)");
            return dos && ex ? 0 : 1;
        }
    }
    for (int i = 1; i < argc; i++) {
        if ((!strcmp(argv[i], "--musicwav") || !strcmp(argv[i], "--sfxwav")) && i + 1 < argc) {
            SDL_Init(0);
            if (!game_init(g, find_data(data_arg))) return 1;          /* exe tables for the effects */
            int r = snd_render_wav(find_data(data_arg), argv[i + 1], argv[i][2] == 'm' ? 150.0f : 7.0f,
                                   argv[i][2] == 's');
            SDL_Quit();
            return r ? 1 : 0;
        }
        if (!strcmp(argv[i], "--amigamusic") && i + 1 < argc) {    /* test: the Amiga intro music */
            SDL_Init(0);
            if (!game_init(g, find_data(data_arg))) return 1;
            amiga_style(g, 1);
            if (!amiga_seq_start(0)) { printf("no Amiga intro\n"); return 1; }
            int peak = snd_render_amiga_music_wav(argv[i + 1], 40.0f);
            SDL_Quit();
            return peak > 1000 ? 0 : 1;
        }
        if (!strcmp(argv[i], "--amigawav") && i + 1 < argc) {      /* test: the 52 Amiga effects */
            SDL_Init(0);
            if (!game_init(g, find_data(data_arg))) return 1;
            int peak = snd_render_amiga_wav(argv[i + 1]);
            printf("amiga effects: %s, peak %d, robot sounds", g->have_amiga_snd ? "loaded" : "MISSING", peak);
            for (int k = 0; k < 33; k++) printf(" %d", g->ami_robot_fx[k]);
            printf(", room hums");
            for (int k = 0; k < 9; k++) printf(" 0x%X", g->ami_room_fx[k]);
            printf("\n");
            SDL_Quit();
            return peak > 1000 ? 0 : 1;
        }
        if (!strcmp(argv[i], "--padinfo")) {
            SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
            printf("at start: %d joystick(s)\n", SDL_NumJoysticks());
            for (int t = 0; t < 30; t++) { SDL_PumpEvents(); SDL_Delay(100); }
            printf("after 3 s: %d joystick(s)\n", SDL_NumJoysticks());
            for (int j = 0; j < SDL_NumJoysticks(); j++)
                printf("  %d: %s, game controller: %s (%s)\n", j, SDL_JoystickNameForIndex(j),
                       SDL_IsGameController(j) ? "yes" : "no", SDL_IsGameController(j) ? SDL_GameControllerNameForIndex(j) : "-");
            SDL_Quit();
            return 0;
        }
        if (!strcmp(argv[i], "--gendump") || !strcmp(argv[i], "--findseed")) {
            SDL_Init(0);
            int r = gentest_main(find_data(data_arg), argc, argv);
            SDL_Quit();
            return r;
        }
    }
    if (want_shot) {
        SDL_Init(0);
        if (!game_init(g, find_data(data_arg))) return 1;
        int r = shot_mode(g, argc, argv);
        SDL_Quit();
        return r > 0 ? 0 : 1;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (!data_arg && !import_data_ok(find_data(NULL))) auto_import();
    if (!game_init(g, find_data(data_arg))) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Day of the Viper 3D", missing_text(), NULL);
        return 1;
    }
    snd_open(find_data(data_arg), mute || smoke);
    {
        char *pref = SDL_GetPrefPath("super7", "viper3d");
        if (pref) {
            snprintf(g->savepath, sizeof g->savepath, "%sviper3d.sav", pref);
            snprintf(g_cfg, sizeof g_cfg, "%sviper3d.cfg", pref);
            SDL_free(pref);
        }
        g_full = 1;                                     /* first start: fullscreen */
        FILE *f = g_cfg[0] ? fopen(g_cfg, "r") : NULL;
        if (f) {
            char line[64];
            while (fgets(line, sizeof line, f)) {
                int v;
                if (sscanf(line, "fullscreen=%d", &v) == 1) g_full = v != 0;
                if (sscanf(line, "style=%d", &v) == 1) g_style = v != 0;
                if (sscanf(line, "classic=%d", &v) == 1) g_classic = v != 0;
            }
            fclose(f);
        }
        for (int i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "--windowed")) g_full = 0;
            if (!strcmp(argv[i], "--fullscreen")) g_full = 1;
            if (!strcmp(argv[i], "--amiga")) g_style = 1;
            if (!strcmp(argv[i], "--dos")) g_style = 0;
        }
        g_game = g;
        amiga_style(g, g_style);
        game_set_classic(g, g_classic);
        if (smoke) g_full = 0;
    }
    SDL_Window *win = SDL_CreateWindow("Day of the Viper 3D", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, SCR_W, SCR_H,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                       (smoke ? SDL_WINDOW_HIDDEN : 0) | (g_full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    g_win = win;
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_RenderSetLogicalSize(ren, SCR_W, SCR_H);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                         SCR_W, SCR_H);
    SDL_ShowCursor(SDL_DISABLE);                /* the original pointer is drawn by ui.c */
    int frame = 0;

    SDL_GameController *pad = NULL;
    if (!nopad)
        for (int i = 0; i < SDL_NumJoysticks(); i++)
            if (SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); break; }

    Uint64 last = SDL_GetPerformanceCounter();
    int running = 1;
    int rmb = 0, rmb_drag = 0, rmb_x = 0, rmb_y = 0;   /* right button: click = identify, drag = look */
    int lmb_fire = 0;                                   /* left button held inside the view, weapon on */
    char title[192] = "";
    Ui *u = &g->ui;
    const char *datadir = find_data(data_arg);
    if (!smoke && !nointro && seq_init(datadir)) {
        seq_start(0);
        g_seq_kind = 0; g_style_changed = 0;
        if (seq_loop(ren, tex, &pad, nopad) == 2) running = 0;
        g_seq_kind = -1;
    }
    last = SDL_GetPerformanceCounter();
    while (running) {
        /* end of the game: VIPER-5 LINK TERMINATED (after 2 s) or the terminal's final text (once it is typed
         * or when its panel is closed) -> end sequence, then a new game or quit */
        if (g->end_state && ((g->end_state < 3 && g->end_t > 2.0f) ||
                             (g->end_state == 3 && (u->text_done >= u->text_n || !u->view_mode)))) {
            int r = 1;
            if (seq_init(datadir)) { seq_start(g->end_state); g_seq_kind = g->end_state; r = seq_loop(ren, tex, &pad, nopad); g_seq_kind = -1; }
            if (r == 2) break;
            char keep[600];
            memcpy(keep, g->savepath, sizeof keep);
            game_init(g, datadir);
            memcpy(g->savepath, keep, sizeof keep);
            amiga_style(g, g_style);
            game_set_classic(g, g_classic);
            last = SDL_GetPerformanceCounter();
            continue;
        }
        if (g->classic_changed) { g->classic_changed = 0; g_classic = g->classic; save_cfg(); }
        if (g->style_req) { g->style_req = 0; style_toggle(); }
        Input in = {0};
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (fullscreen_key(&e)) continue;
            switch (e.type) {
            case SDL_QUIT: running = 0; break;
            case SDL_KEYDOWN:
                if (e.key.repeat) break;
                if (u->prompt) {                        /* YES/NO question: Y/Enter or N/Esc */
                    SDL_Keycode kc = e.key.keysym.sym;
                    if (kc == SDLK_y || kc == SDLK_RETURN) ui_answer(g, 1);
                    else if (kc == SDLK_n || kc == SDLK_ESCAPE) ui_answer(g, 0);
                    break;
                }
                if (u->view_mode == 3) {                /* storage keypad: digits and Enter */
                    SDL_Keycode kc = e.key.keysym.sym;
                    if (kc >= SDLK_0 && kc <= SDLK_9) { ui_keypad_key(g, '0' + (int)(kc - SDLK_0)); break; }
                    if (kc >= SDLK_KP_1 && kc <= SDLK_KP_9) { ui_keypad_key(g, '1' + (int)(kc - SDLK_KP_1)); break; }
                    if (kc == SDLK_KP_0) { ui_keypad_key(g, '0'); break; }
                    if (kc == SDLK_RETURN || kc == SDLK_KP_ENTER) { ui_keypad_key(g, '\r'); break; }
                }
                if (u->view_mode == 1) {                /* turbolift: keys 1-5 */
                    SDL_Keycode kc = e.key.keysym.sym;
                    if (kc >= SDLK_1 && kc <= SDLK_5) { ui_lift_choose(g, (int)(kc - SDLK_1)); break; }
                }
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE:                       /* QUIT WITHOUT SAVING? (disk menu) */
                    u->prompt = 3; ui_message(g, exe_str(EXE_DS + 0x6D7C), 7);
                    break;
                case SDLK_m: in.toggle_map = 1; break;
                case SDLK_v: classic_toggle(); break;             /* port 1.1: classic view */
                case SDLK_f:                             /* weapon button */
                    ui_click(g, (u->hs[4].x0 + u->hs[4].x1) / 2, (u->hs[4].y0 + u->hs[4].y1) / 2, 1);
                    break;
                case SDLK_p:                             /* pause button */
                    ui_click(g, (u->hs[51].x0 + u->hs[51].x1) / 2, (u->hs[51].y0 + u->hs[51].y1) / 2, 1);
                    break;
                case SDLK_PAGEUP: if (getenv("VIPER_DEV")) in.floor_delta = 1; break;    /* development aid only */
                case SDLK_PAGEDOWN: if (getenv("VIPER_DEV")) in.floor_delta = -1; break;
                case SDLK_SPACE: in.use = 1; break;
                }
                break;
            case SDL_MOUSEMOTION:
                if (rmb && !rmb_drag && abs(e.motion.x - rmb_x) + abs(e.motion.y - rmb_y) > 12) {
                    rmb_drag = 1;
                    SDL_SetRelativeMouseMode(SDL_TRUE);
                }
                if (rmb_drag) in.turn += e.motion.xrel * 0.0035f;
                else {
                    u->ptr_x = (float)e.motion.x / UI_SCALE;
                    u->ptr_y = (float)e.motion.y / UI_SCALE;
                }
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.button == SDL_BUTTON_RIGHT) { rmb = 1; rmb_drag = 0; rmb_x = e.button.x; rmb_y = e.button.y; }
                else if (e.button.button == SDL_BUTTON_LEFT) {
                    int px = (int)u->ptr_x, py = (int)u->ptr_y;
                    if (u->weapon_on && !u->paused && u->sel < 0 && !u->view_mode && ui_in_view(px, py)) lmb_fire = 1;
                    else ui_click(g, px, py, 1);
                }
                break;
            case SDL_MOUSEBUTTONUP:
                if (e.button.button == SDL_BUTTON_RIGHT) {
                    if (!rmb_drag) ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 3);
                    else SDL_SetRelativeMouseMode(SDL_FALSE);
                    rmb = rmb_drag = 0;
                } else if (e.button.button == SDL_BUTTON_LEFT) { lmb_fire = 0; ui_release(g); }
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (!pad && !nopad) pad = SDL_GameControllerOpen(e.cdevice.which);
                break;
            case SDL_CONTROLLERDEVICEREMOVED:       /* pad asleep / unplugged: drop it, take another one */
                if (pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))) {
                    SDL_GameControllerClose(pad);
                    pad = NULL;
                    u->pad_nav = 0;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                if (u->prompt) {        /* YES/NO question: A = yes (cockpit mode: the framed box), B = no */
                    int b = e.cbutton.button;
                    if (b == SDL_CONTROLLER_BUTTON_A) {
                        if (u->pad_nav) ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 1); else ui_answer(g, 1);
                    } else if (b == SDL_CONTROLLER_BUTTON_B) ui_answer(g, 0);
                    else if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ||
                             b == SDL_CONTROLLER_BUTTON_DPAD_UP || b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
                        ui_cockpit_mode(g, 1);
                        ui_pad_nav(g, (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) - (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT),
                                   (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) - (b == SDL_CONTROLLER_BUTTON_DPAD_UP));
                    }
                    break;
                }
                {
                    int b = e.cbutton.button;
                    int dpad = b == SDL_CONTROLLER_BUTTON_DPAD_UP || b == SDL_CONTROLLER_BUTTON_DPAD_DOWN ||
                               b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
                    int panel = u->view_mode == 3 || u->view_mode == 4;     /* keypad, cubicles: clicks */
                    if (u->view_mode == 1 && !u->pad_nav) {                  /* turbolift: D-pad chooses, A rides */
                        if (b == SDL_CONTROLLER_BUTTON_DPAD_UP && u->lift_sel > 0) { u->lift_sel--; break; }
                        if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN && u->lift_sel < 4) { u->lift_sel++; break; }
                        if (b == SDL_CONTROLLER_BUTTON_A) { ui_lift_choose(g, u->lift_sel); break; }
                        if (b == SDL_CONTROLLER_BUTTON_B) { u->view_mode = 0; break; }
                    }
                    if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) { ui_cockpit_mode(g, !u->pad_nav); break; }
                    if (dpad) {                                             /* cockpit mode: next element */
                        ui_cockpit_mode(g, 1);
                        ui_pad_nav(g, (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) - (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT),
                                   (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) - (b == SDL_CONTROLLER_BUTTON_DPAD_UP));
                        break;
                    }
                    if (u->pad_nav || panel) {                              /* cockpit mode: A click, X name, B back */
                        if (b == SDL_CONTROLLER_BUTTON_A) { ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 1); break; }
                        if (b == SDL_CONTROLLER_BUTTON_X) { ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 3); break; }
                        if (b == SDL_CONTROLLER_BUTTON_B) {
                            if (panel) u->view_mode = 0;
                            ui_cockpit_mode(g, 0);
                            break;
                        }
                    }
                    switch (b) {                                            /* action mode */
                    case SDL_CONTROLLER_BUTTON_A: in.use = 1; break;
                    case SDL_CONTROLLER_BUTTON_B:                    /* weapon button */
                        ui_click(g, (u->hs[4].x0 + u->hs[4].x1) / 2, (u->hs[4].y0 + u->hs[4].y1) / 2, 1);
                        break;
                    case SDL_CONTROLLER_BUTTON_Y: in.toggle_map = 1; break;
                    case SDL_CONTROLLER_BUTTON_X:                    /* scanner button */
                        ui_click(g, (u->hs[7].x0 + u->hs[7].x1) / 2, (u->hs[7].y0 + u->hs[7].y1) / 2, 1);
                        break;
                    case SDL_CONTROLLER_BUTTON_BACK:                 /* disk menu button */
                        ui_click(g, (u->hs[8].x0 + u->hs[8].x1) / 2, (u->hs[8].y0 + u->hs[8].y1) / 2, 1);
                        break;
                    case SDL_CONTROLLER_BUTTON_START:                /* pause button */
                        ui_click(g, (u->hs[51].x0 + u->hs[51].x1) / 2, (u->hs[51].y0 + u->hs[51].y1) / 2, 1);
                        break;
                    }
                }
                break;
            case SDL_CONTROLLERBUTTONUP:
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A) ui_release(g);
                break;
            }
        }
        if (g->quit) running = 0;
        if (smoke && ++frame > smoke) running = 0;
        const Uint8 *k = SDL_GetKeyboardState(NULL);
        in.move = (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP]) - (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN]);
        in.strafe = k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A];
        in.turn_rate = (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_E]) - (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_Q]);
        int centre_fire = k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL];
        if (pad && !SDL_GameControllerGetAttached(pad)) { SDL_GameControllerClose(pad); pad = NULL; }
        static int pad_scan;
        if (!pad && !nopad && (pad_scan++ % 60) == 0)          /* look for a (re)connected pad once a second */
            for (int i = 0; i < SDL_NumJoysticks() && !pad; i++)
                if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
        {                                       /* keypad / cubicles: cockpit mode while they are shown */
            static int forced;
            int panel = u->view_mode == 3 || u->view_mode == 4;
            if (pad && panel) { if (!u->pad_nav) { ui_cockpit_mode(g, 1); forced = 1; } }
            else if (forced) { ui_cockpit_mode(g, 0); forced = 0; }
        }
        if (pad) {
            float lx = axis(pad, SDL_CONTROLLER_AXIS_LEFTX), ly = axis(pad, SDL_CONTROLLER_AXIS_LEFTY);
            float rx = axis(pad, SDL_CONTROLLER_AXIS_RIGHTX), ry = axis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
            if (u->pad_nav) ui_cockpit_sticks(g, lx, ly, rx, ry, 1.0f / 60);   /* cockpit mode: sticks select */
            else {                                                            /* action mode: walk and turn */
                if (lx || ly) { in.strafe = lx; in.move = -ly; }
                if (rx) in.turn_rate = rx * 1.4f;
            }
            int trig = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000 ||
                       SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
            if (trig) {             /* in cockpit mode with the pointer in the right monitor: fire at the pointer */
                if (u->view_mode || u->prompt || u->paused) { }   /* an open panel or a question: nothing to shoot at */
                else if (u->pad_nav && ui_in_view((int)u->ptr_x, (int)u->ptr_y)) { if (g->chip[11] == 1) u->weapon_on = 1; lmb_fire = 2; }
                else { ui_cockpit_mode(g, 0); centre_fire = 1; }
            } else if (lmb_fire == 2) lmb_fire = 0;
        }
        if (centre_fire) {                              /* fire at the centre of the right monitor */
            if (g->chip[11] == 1) u->weapon_on = 1;     /* arming needs the weapon element */
            u->ptr_x = VIEW_X0 + VIEW_W / 2.0f;
            u->ptr_y = VIEW_Y0 + VIEW_H / 2.0f;
            lmb_fire = 3;
        } else if (lmb_fire == 3) lmb_fire = 0;
        if (lmb_fire && u->weapon_on && ui_in_view((int)u->ptr_x, (int)u->ptr_y)) {
            in.fire = 1;
            in.aim_set = 1;
            in.aim_x = (u->ptr_x - VIEW_X0) / VIEW_W * 2 - 1;
            in.aim_y = (u->ptr_y - VIEW_Y0) / VIEW_H * 2 - 1;
            in.aim_free_y = lmb_fire == 3;              /* centre fire: height from the robot */
        }

        if (smoke) {
            in.move = 1; in.turn_rate = (frame / 90) % 2 ? 0.6f : 0;
            if (frame % 30 < 5) {
                u->weapon_on = 1; in.fire = 1; in.aim_set = 1;
                u->ptr_x = VIEW_X0 + VIEW_W / 2.0f; u->ptr_y = VIEW_Y0 + VIEW_H / 2.0f;
            }
            if (frame == 20) ui_click(g, (u->hs[6].x0 + u->hs[6].x1) / 2, (u->hs[6].y0 + u->hs[6].y1) / 2, 1);
        }
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last) / SDL_GetPerformanceFrequency();
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        game_update(g, &in, dt);
        render_frame(g, fb);

        char t[192];
        snprintf(t, sizeof t, "Day of the Viper 3D  |  Building %d  Floor %d%s", g->fl.building, g->fl.floor,
                 u->pad_nav ? "  |  cockpit mode: A click, X name, B/LB back" : "");
        if (strcmp(t, title)) { strcpy(title, t); SDL_SetWindowTitle(win, title); }

        SDL_UpdateTexture(tex, NULL, fb, SCR_W * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        if (smoke) {
            if (!running && smoke_out) {
                /* SDL_RenderReadPixels crashes in sdl2-compat (SDL3.dll) here: save the uploaded frame */
                SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(fb, SCR_W, SCR_H, 32, SCR_W * 4,
                                                                     SDL_PIXELFORMAT_RGB888);
                SDL_SaveBMP(sf, smoke_out);
                SDL_FreeSurface(sf);
                SDL_RendererInfo ri;
                SDL_GetRendererInfo(ren, &ri);
                printf("smoke: %d frames presented, video %s, renderer %s -> %s\n", smoke,
                       SDL_GetCurrentVideoDriver(), ri.name, smoke_out);
            }
        }
        SDL_RenderPresent(ren);
    }
    if (pad) SDL_GameControllerClose(pad);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    snd_close();
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
