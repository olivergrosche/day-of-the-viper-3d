/* The real program with an artificial gamepad: hidden window, no sound, no real controller. Plays what a person with a
 * gamepad has to do: walk, turn, fire, map, scanner, use and put down a thing, lift, storage code, save and load.
 *   tests/padplay.sh <data folder>      wanted: 0 failures */
#include <SDL.h>
static SDL_Window *hidden_window(const char *t, int x, int y, int w, int h, Uint32 f) { return SDL_CreateWindow(t, x, y, w, h, (f | SDL_WINDOW_HIDDEN) & ~(Uint32)SDL_WINDOW_FULLSCREEN_DESKTOP); }
static char *own_folder(const char *a, const char *b) { (void)a; (void)b; return SDL_strdup(getenv("PADPLAY_DIR")); }     /* never the player's own save and settings */
#define SDL_CreateWindow hidden_window
#define SDL_GetPrefPath own_folder
#define main port_main
#include "../src/main.c"
#undef main
static SDL_Joystick *J; static int fails; static volatile int done;
static void wait_ms(int ms) { SDL_Delay((Uint32)ms); }
static void press(int b) { SDL_JoystickSetVirtualButton(J, b, 1); wait_ms(70); SDL_JoystickSetVirtualButton(J, b, 0); wait_ms(90); }
static void stick(int axis, int v, int ms) { SDL_JoystickSetVirtualAxis(J, axis, (Sint16)v); wait_ms(ms); SDL_JoystickSetVirtualAxis(J, axis, 0); wait_ms(80); }
#define T(c, ...) do { int k_ = (c); fprintf(stderr, "%s ", k_ ? "ok  " : "FAIL"); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); fails += !k_; } while (0)
enum { A = SDL_CONTROLLER_BUTTON_A, B = SDL_CONTROLLER_BUTTON_B, X = SDL_CONTROLLER_BUTTON_X, Y = SDL_CONTROLLER_BUTTON_Y, LB = SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
       UP = SDL_CONTROLLER_BUTTON_DPAD_UP, DOWN = SDL_CONTROLLER_BUTTON_DPAD_DOWN, LEFT = SDL_CONTROLLER_BUTTON_DPAD_LEFT, RIGHT = SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
       START = SDL_CONTROLLER_BUTTON_START, BACK = SDL_CONTROLLER_BUTTON_BACK };
/* finds the way with the D-pad on a copy of the game, then presses it on the real one */
static int nav(Game *g, int x0, int y0, int x1, int y1)
{
    static Game *c; if (!c) c = malloc(sizeof *c); static uint8_t how[200][320]; static int q[2000][2]; Ui *u = &g->ui;
    if (!u->pad_nav) press(DOWN);
    memcpy(c, g, sizeof *c); memset(how, 0, sizeof how); int h = 0, n = 1, sx = (int)u->ptr_x, sy = (int)u->ptr_y, ex = -1, ey = -1; q[0][0] = sx; q[0][1] = sy; how[sy][sx] = 9;
    static const int dx[5] = { 0, 1, -1, 0, 0 }, dy[5] = { 0, 0, 0, 1, -1 }, key[5] = { 0, RIGHT, LEFT, DOWN, UP }; static int from[200][320][2];
    while (h < n && ex < 0) { int x = q[h][0], y = q[h++][1]; if (x >= x0 && x <= x1 && y >= y0 && y <= y1) { ex = x; ey = y; break; }
        for (int k = 1; k <= 4; k++) { c->ui.ptr_x = (float)x; c->ui.ptr_y = (float)y; ui_pad_nav(c, dx[k], dy[k]); int X = (int)c->ui.ptr_x, Y = (int)c->ui.ptr_y; if (X < 0 || Y < 0 || X > 319 || Y > 199 || how[Y][X] || n >= 2000) continue; how[Y][X] = (uint8_t)k; from[Y][X][0] = x; from[Y][X][1] = y; q[n][0] = X; q[n++][1] = Y; } }
    if (ex < 0) return 0;
    int keys[200], m = 0; for (int x = ex, y = ey; how[y][x] != 9 && m < 200;) { keys[m++] = key[how[y][x]]; int a = from[y][x][0], b = from[y][x][1]; x = a; y = b; }
    while (m) press(keys[--m]);
    return u->ptr_x >= x0 && u->ptr_x <= x1 && u->ptr_y >= y0 && u->ptr_y <= y1;
}
static int nav_hs(Game *g, int h) { Hotspot *b = &g->ui.hs[h]; return nav(g, b->x0, b->y0, b->x1, b->y1); }
static void put(Game *g, float x, float y, int h) { g->pl.x = x + .5f; g->pl.y = y + .5f; g->pl.a = (h - 2) * 1.5707963f; g->last_cx = (int)x; g->last_cy = (int)y; for (int i = 0; i < MAX_ROBOTS; i++) g->robots[i].alive = 0; }
static int find(Game *g, int type, int *x, int *y, int *h) { static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 }; for (*y = 0; *y < MAZE_H; ++*y) for (*x = 0; *x < MAZE_W; ++*x) if ((g->maze.cell[*y][*x] & 15) == type) for (*h = 1; *h <= 4; ++*h) { int X = *x - dx[*h], Y = *y - dy[*h]; if (X >= 0 && Y >= 0 && X < MAZE_W && Y < MAZE_H && (g->maze.cell[Y][X] & 15) == 3) return 1; } return 0; }
static int player(void *arg)
{
    (void)arg; for (int i = 0; i < 100 && !g_game; i++) wait_ms(50); wait_ms(1200); Game *g = g_game; Ui *u = &g->ui; int x, y, h;
    if (g->classic) game_set_classic(g, 0);
    put(g, 9, 10, 2); wait_ms(100); float x0 = g->pl.x, a0 = g->pl.a; stick(SDL_CONTROLLER_AXIS_LEFTY, -32000, 600); T(g->pl.x - x0 > 0.8f, "left stick forward walks (%.1f cells)", g->pl.x - x0);
    stick(SDL_CONTROLLER_AXIS_RIGHTX, 30000, 350); T(g->pl.a - a0 > 0.5f, "right stick turns (%.2f rad)", g->pl.a - a0);
    int m = u->lmode; press(Y); T((u->lmode == 1) != (m == 1), "Y switches the map (%d -> %d)", m, u->lmode); if (u->lmode != 1) press(Y);
    press(X); T(u->scan_t > 0 || !strncmp(u->msg, "AREA", 4), "X scans: %s", u->msg);
    float t0 = g->pl.weapon_temp; SDL_JoystickSetVirtualAxis(J, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32000); wait_ms(150); SDL_JoystickSetVirtualAxis(J, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768); wait_ms(80); T(g->pl.weapon_temp > t0 && u->weapon_on, "RT fires");
    press(START); T(u->paused, "Start pauses"); press(START); T(!u->paused, "Start goes on");
    /* shield */
    int s0 = g->shield_on; press(LB); T(nav_hs(g, 5), "D-pad gets to the shield button"); press(A); T(g->shield_on != s0, "A switches the shield (%d -> %d)", s0, g->shield_on);
    /* use a thing: A twice on its box */
    memset(g->inv, 0, sizeof g->inv); g->inv[2] = 0x0E; g->inv[3] = 0x30; g->pl.energy = 40; T(nav_hs(g, 19), "D-pad gets to box 3"); press(A); T(u->sel == 19, "A chooses the crystal"); press(A); T(g->pl.energy > 60 && !g->inv[2], "A again uses it (energy %.0f)", g->pl.energy);
    /* put a thing down on the empty floor */
    put(g, 9, 10, 2); g->maze.cell[10][9] &= (uint16_t)~0x7F0; T(nav_hs(g, 20), "D-pad gets to box 4"); press(A); T(nav_hs(g, 53), "with a thing chosen the D-pad gets to the floor window"); press(A); T(!g->inv[3] && (g->maze.cell[10][9] >> 4 & 0x7F) == 0x30, "A puts it down (floor %02X)", g->maze.cell[10][9] >> 4 & 0x7F); g->maze.cell[10][9] &= (uint16_t)~0x7F0;
    press(B); T(!u->pad_nav, "B leaves the cockpit");
    /* a disk in its room, walking in with the stick */
    if (find(g, 8, &x, &y, &h)) { static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 }; memset(g->inv, 0, sizeof g->inv); g->inv[0] = 5; put(g, (float)(x - 2 * dx[h]), (float)(y - 2 * dy[h]), h); stick(SDL_CONTROLLER_AXIS_LEFTY, -32000, 1000); T((int)g->pl.x == x && (int)g->pl.y == y && g->inv[1] == 6, "walking into the terminal room takes the disk (box 2: %02X)", g->inv[1]);
        g->chip[10] = 1; press(LB); nav_hs(g, 18); press(A); press(A); T(g->hdd[0] == 1, "A twice loads it (%s)", u->msg); press(B); }
    /* lift */
    if (find(g, 5, &x, &y, &h)) { put(g, (float)x, (float)y, h); wait_ms(100); press(A); T(u->prompt == 4, "A in the lift asks: %s", u->msg); press(A); T(u->view_mode == 1, "A = yes, the floors are shown"); press(DOWN); press(DOWN); press(A); wait_ms(200); T(g->floor == 2, "two down, A: floor %d", g->floor + 1); }
    /* storage room */
    if (find(g, 9, &x, &y, &h)) { put(g, (float)x, (float)y, h); snprintf(g->combo[g->floor], 7, "13507"); g->combo_n = g->floor + 1; wait_ms(100); press(A); T(u->view_mode == 3, "A shows the keypad");
        static const char *code = "13507"; int all = 1; for (const char *c = code; *c; c++) { int n = (int)strlen(u->keypad), hit = 0; for (int k = 0; k < 24 && !hit; k++) { char was[6]; strcpy(was, u->keypad); (void)was; float bx = u->ptr_x, by = u->ptr_y; (void)bx; (void)by; static const int order[24] = { 0,RIGHT,RIGHT,DOWN,LEFT,LEFT,DOWN,RIGHT,RIGHT,DOWN,LEFT,LEFT,UP,UP,UP,UP,RIGHT,DOWN,DOWN,DOWN,LEFT,UP,RIGHT,UP }; if (order[k]) press(order[k]); u->keypad[n] = 0; press(A); if ((int)strlen(u->keypad) == n + 1 && u->keypad[n] == *c) hit = 1; else u->keypad[n] = 0; if (u->view_mode != 3) { u->view_mode = 3; u->keypad[n] = 0; } } all &= hit; }
        T(all && !strcmp(u->keypad, code), "D-pad and A type the code (%s)", u->keypad); for (int k = 0; k < 12 && u->view_mode == 3; k++) { press(k < 4 ? DOWN : RIGHT); char keep[6]; strcpy(keep, u->keypad); press(A); if (u->view_mode == 3) strcpy(u->keypad, keep); } T(u->view_mode == 4 && g->storage_open[g->floor], "Enter opens the store: %s", u->msg); press(B); }
    /* save, change something, load */
    press(BACK); T(u->lmode == 2, "Back shows the disk menu"); int saved = 0, k; for (k = 0; k < 40 && !saved; k++) { if (u->prompt == 2) saved = 1; else if (u->prompt) { press(B); press(DOWN); } else { Hotspot *b = NULL; for (int i = 0; i < u->nhs; i++) if (strstr(u->hs[i].name, "SAVE") && u->hs[i].x1 - u->hs[i].x0 > 2) b = &u->hs[i]; if (!b) break; nav(g, b->x0, b->y0, b->x1, b->y1); press(A); } }
    T(saved, "the D-pad gets to SAVE"); int floor = g->floor; press(A); wait_ms(200); T(!strncmp(u->msg, "GAME SAVED", 10), "saved: %s", u->msg); g->inv[5] = 0x2F; g->pl.energy = 20;
    for (k = 0; k < 10 && u->prompt != 1; k++) { Hotspot *b = NULL; for (int i = 0; i < u->nhs; i++) if (strstr(u->hs[i].name, "LOAD") && u->hs[i].x1 - u->hs[i].x0 > 2) b = &u->hs[i]; if (!b) break; if (u->lmode != 2) press(BACK); nav(g, b->x0, b->y0, b->x1, b->y1); press(A); } T(u->prompt == 1, "the D-pad gets to LOAD"); press(A); wait_ms(300); T(g->inv[5] == 0 && g->pl.energy > 20 && g->floor == floor, "loaded: %s", u->msg);
    /* dead: the end sequence must be left with the gamepad too */
    done = 1; g->quit = 1; return 0;
}
int main(int ac, char **av)
{
    SDL_SetMainReady(); SDL_SetHint("SDL_JOYSTICK_HIDAPI", "0"); SDL_SetHint("SDL_XINPUT_ENABLED", "0"); SDL_SetHint("SDL_JOYSTICK_RAWINPUT", "0"); SDL_SetHint("SDL_DIRECTINPUT_ENABLED", "0"); SDL_SetHint("SDL_JOYSTICK_WGI", "0"); SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1"); SDL_SetHint("SDL_JOYSTICK_GAMEINPUT", "0");
    if (SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_VIDEO)) { fprintf(stderr, "%s\n", SDL_GetError()); return 2; }
    int real = SDL_NumJoysticks(), id = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0); J = SDL_JoystickOpen(id); fprintf(stderr, "real controllers seen: %d, artificial one: %s\n", real, J ? "yes" : SDL_GetError()); if (!J) return 2;
    SDL_JoystickSetVirtualAxis(J, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768); SDL_JoystickSetVirtualAxis(J, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768); SDL_CreateThread(player, "player", NULL);
    char *args[] = { "viper3d", "--data", av[1], "--nointro", "--dos", "--windowed", NULL }; int r = port_main(6, args); fprintf(stderr, "%s, %d failures\n", done ? "played to the end" : "THE PROGRAM ENDED EARLY", fails + !done); return r || fails || !done;
}
