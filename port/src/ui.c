/* Day of the Viper – the original screen (MAINSCRN.SDW) and its panels, drawn like the original:
 * a 320x200 screen in EGA colour indices, every widget at the original coordinates with the
 * original font and sprites, composed at 4x. The RIGHT MONITOR shows the 3D view (render.c).
 * Sources: REVERSE.md › Screen and › Panels (hotspot table 1775:0572, click dispatcher 0x07E40,
 * object handling 0x0720C, buttons 0x08D42/0x0924E/0x08986/0x08AA0/0x08B48/0x08C4C, pause 0x0831E). */
#include "viper.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define T_FONT    (EXE_DS + 0x4EC0)      /* '!'..'Z', 5 bytes per glyph, bottom row first, MSB left */
#define T_CURSOR  (EXE_DS + 0x4FE2)      /* 8x8 pointer shapes, bottom row first */
#define T_HOT     (EXE_FAR + 0x0572)     /* hotspot records: x0 y0 x1 y1 name */
#define N_HOT     57
#define T_SPR     (EXE_FAR + 0x0E34)     /* OBJS rects: 0-3 pressed arrows, 4-7 arrows, 8 light off, 9 on */
#define T_ITEMREC (EXE_FAR + 0x07AC)     /* item c: icon rect x0 y0 x1 y1 at +10c, name at +10c+8 */
#define T_WEAPON  (EXE_FAR + 0x0086)     /* 6 bytes per weapon level: item, power, ? */
#define T_SHIELD  (EXE_FAR + 0x00A8)     /* 8 bytes per shield level: item, ... */
#define T_CHIPN   (EXE_DS + 0x2F68)      /* chip sprites: pairs count */
#define T_CHIPW   (EXE_DS + 0x2F90)      /* chip sprites: width */
#define T_CHIPD   (EXE_DS + 0x2FB8)      /* chip sprite i at +i*0x18A: [colour, count] pairs, bottom-up */
#define T_SMALL   (EXE_FAR + 0x0B1C)     /* small 10x8 item icons in OBJS: rect per item, 8 bytes */
#define T_CUBICLE (EXE_FAR + 0x0F56)     /* storage cubicles in the right monitor, 10 bytes each */
#define T_KEYS    (EXE_FAR + 0x0128)     /* storage keypad keys 0..9, Enter (8 bytes) */
#define T_RECBTN  (EXE_FAR + 0x0E84)     /* recorder buttons +5 +1 delete -1 -5 (10 bytes, name) */
#define H_CUB0    100                    /* internal ids for the 6 storage cubicles */

/* hotspot indices (order of the table) */
enum { H_FWD, H_LEFT, H_RIGHT, H_BACK, H_WEAPON, H_SHIELD, H_PLOTTER, H_SCANNER, H_DISK, H_CIRCUIT,
       H_BLDG, H_FLOOR, H_LMON, H_MSG, H_HEADING, H_SENSOR, H_RMON, H_BOX0,
       H_ENERGY = 27, H_DAMAGE, H_HDD, H_FDD, H_LOAD, H_SAVE, H_QUIT, H_PLOTDISP, H_CHIP0,
       H_COORDS = 48, H_TEMP, H_SHIELDG, H_PAUSE, H_OBJECT = 53, H_RECORDER = 55, H_BUD };

/* indicator lights (sprite top-left = call position y - 2, checked pixel-exact against MAINSCRN) */
enum { L_PLOTTER, L_SCANNER, L_WEAPON, L_SHIELD, L_DISK, L_CIRCUIT };
static const int light_pos[6][2] = { { 6, 128 }, { 59, 128 }, { 251, 128 }, { 304, 128 }, { 6, 176 }, { 304, 176 } };

static uint8_t byte_at(long lin) { return (uint8_t)(exe_u16(lin) & 0xFF); }
static void draw_room_panel(Game *g);
static Hotspot *H(Game *g, int i) { return &g->ui.hs[i]; }

static void fill(Ui *u, int x0, int y0, int x1, int y1, int c)       /* f_01D9E: inclusive */
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (x >= 0 && y >= 0 && x < ORIG_W && y < ORIG_H) u->scr[y][x] = (uint8_t)c;
}

static void frame(Ui *u, int x0, int y0, int x1, int y1, int c)      /* f_01BA2: rectangle outline */
{
    for (int x = x0; x <= x1; x++) { fill(u, x, y0, x, y0, c); fill(u, x, y1, x, y1, c); }
    for (int y = y0; y <= y1; y++) { fill(u, x0, y, x0, y, c); fill(u, x1, y, x1, y, c); }
}

/* draw rows [r0..4] of a glyph upwards from baseline y (row r0 at y), like f_1256F */
static void glyph(Ui *u, int x, int y, int ch, int r0, int c)
{
    if (ch < '!' || ch > 'Z') return;
    long g = T_FONT + (ch - '!') * 5;
    for (int r = r0; r < 5; r++) {
        uint8_t b = byte_at(g + r);
        int yy = y - (r - r0);
        for (int k = 0; k < 5; k++)
            if (b & (0x80 >> k) && yy >= 0 && yy < ORIG_H && x + k < ORIG_W) u->scr[yy][x + k] = (uint8_t)c;
    }
}

static void print_glyph_line(Ui *u, int x, int y, const char *s, int fg)   /* f_01086 */
{
    for (int i = 0; s[i]; i++) glyph(u, x + i * 6, y, (unsigned char)s[i], 0, fg);
}

static void print_at(Ui *u, int x, int y, const char *s, int fg, int bg)   /* f_0101E */
{
    int n = (int)strlen(s);
    fill(u, x, y - 4, x + n * 6 - 1, y + 1, bg);
    for (int i = 0; i < n; i++) glyph(u, x + i * 6, y, (unsigned char)s[i], 0, fg);
}

/* copy a rectangle of the untouched OBJS sheet to the screen, top-left at (dx,dy) */
static void blit_objs(Ui *u, int x0, int y0, int x1, int y1, int dx, int dy)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int X = dx + x - x0, Y = dy + y - y0;
            if (X < 0 || Y < 0 || X >= ORIG_W || Y >= ORIG_H || x >= u->objs.w || y >= u->objs.h) continue;
            u->scr[Y][X] = u->objs.px[y * u->objs.w + x];
        }
}

/* copy a rectangle of any sheet (Amiga style: Objects/Misc) */
static void blit_img(Ui *u, const Image *im, int x0, int y0, int x1, int y1, int dx, int dy)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int X = dx + x - x0, Y = dy + y - y0;
            if (X < 0 || Y < 0 || X >= ORIG_W || Y >= ORIG_H || x >= im->w || y >= im->h) continue;
            u->scr[Y][X] = im->px[y * im->w + x];
        }
}

/* masked blit like the Amiga's 0x174D4 (A0 picture, A2 mask) */
static void blit_mask(Ui *u, const Image *im, const Image *mk, int sx, int sy, int w, int h, int dx, int dy)
{
    if (!im->px) return;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int X = dx + x, Y = dy + y, xs = sx + x, ys = sy + y;
            if (X < 0 || Y < 0 || X >= ORIG_W || Y >= ORIG_H || xs >= im->w || ys >= im->h) continue;
            if (mk->px && !mk->px[ys * mk->w + xs]) continue;
            u->scr[Y][X] = im->px[ys * im->w + xs];
        }
}
static void misc_blit(Ui *u, int sx, int sy, int w, int h, int dx, int dy) { blit_mask(u, &u->misc_ami, &u->miscm_ami, sx, sy, w, h, dx, dy); }

/* Amiga Objects.gfx: item code c -> slot c-1, column-major; big icons 8 x 11 (22x17 at 10+32col,
 * 1+18row), small icons 4 x 22 (10x8 at 262+16col, 1+9row) */
static int ami_icons(const Ui *u) { return u->ami && u->objs_ami.px; }
static void ami_big(int code, int *x, int *y) { int s = code - 1; *x = 10 + 32 * (s / 11); *y = 1 + 18 * (s % 11); }
static void ami_small(int code, int *x, int *y) { int s = code - 1; *x = 262 + 16 * (s / 22); *y = 1 + 9 * (s % 22); }

static void sprite(Ui *u, int n, int dx, int dy)                     /* f_05BDE */
{
    long r = T_SPR + n * 8;
    blit_objs(u, exe_u16(r), exe_u16(r + 2), exe_u16(r + 4), exe_u16(r + 6), dx, dy);
}

static void item_icon(Ui *u, int code, int dx, int dy)              /* f_05AD8 */
{
    if (code <= 0 || code >= 0x57) return;
    if (ami_icons(u) && code <= 0x51) {
        int x, y; ami_big(code, &x, &y);
        blit_img(u, &u->objs_ami, x, y, x + 21, y + 16, dx, dy);
        return;
    }
    long r = T_ITEMREC + code * 10;
    blit_objs(u, exe_u16(r), exe_u16(r + 2), exe_u16(r + 4), exe_u16(r + 6), dx, dy);
}

int weapon_item(int level) { return exe_u16(T_WEAPON + level * 6); }
int shield_item(int level) { return exe_u16(T_SHIELD + level * 8); }

static void decode_chip(Image *img, int i)
{
    int npairs = exe_u16(T_CHIPN + i * 2), w = exe_u16(T_CHIPW + i * 2);
    long d = T_CHIPD + (long)i * 0x18A, total = 0;
    for (int k = 0; k < npairs; k++) total += byte_at(d + 2 * k + 1);
    img->w = w > 0 ? w : 1;
    img->h = (int)((total + img->w - 1) / img->w);
    img->px = calloc((size_t)img->w * (img->h > 0 ? img->h : 1), 1);
    long pos = 0;
    for (int k = 0; k < npairs; k++) {                /* rows bottom-up like all putimage data */
        int c = byte_at(d + 2 * k), n = byte_at(d + 2 * k + 1);
        for (int j = 0; j < n; j++, pos++) {
            int row = (int)(pos / img->w), col = (int)(pos % img->w);
            if (row < img->h) img->px[(img->h - 1 - row) * img->w + col] = (uint8_t)(c == 0 ? 255 : c);
        }
    }
}

/* chip c drawn with its bottom-left at (x, ybot), like f_05B8A */
static void draw_chip_img(Ui *u, const Image *im, int x, int ybot)
{
    for (int y = 0; y < im->h; y++)
        for (int k = 0; k < im->w; k++) {
            uint8_t c = im->px[y * im->w + k];
            int X = x + k, Y = ybot - (im->h - 1) + y;
            if (c != 255 && X >= 0 && Y >= 0 && X < ORIG_W && Y < ORIG_H) u->scr[Y][X] = c;
        }
}

int ui_init(Game *g)
{
    Ui *u = &g->ui;
    char p[640];
    snprintf(p, sizeof p, "%s/PICS/MAINSCRN.SDW", g->datadir);
    if (!img_load_sdw(&u->mainscrn, p) || u->mainscrn.w != ORIG_W || u->mainscrn.h < ORIG_H) {
        fprintf(stderr, "cannot load %s\n", p);
        return 0;
    }
    snprintf(p, sizeof p, "%s/PICS/OBJS.SDW", g->datadir);
    if (!img_load_sdw(&u->objs, p)) { fprintf(stderr, "cannot load %s\n", p); return 0; }
    for (int y = 0; y < ORIG_H; y++)
        for (int x = 0; x < ORIG_W; x++) {
            uint8_t c = u->mainscrn.px[y * ORIG_W + x];
            u->scr[y][x] = c == 255 ? 0 : c;
        }
    u->nhs = 0;
    for (int i = 0; i < N_HOT && i < MAX_HOTSPOTS; i++) {
        long r = T_HOT + i * 10;
        Hotspot *h = &u->hs[u->nhs++];
        h->x0 = exe_u16(r); h->y0 = exe_u16(r + 2); h->x1 = exe_u16(r + 4); h->y1 = exe_u16(r + 6);
        snprintf(h->name, sizeof h->name, "%s", exe_str(EXE_DS + exe_u16(r + 8)));
    }
    /* left monitor pictures, built like game_init: disk menu = MAINSCRN's left monitor; circuit board =
     * the right monitor's inside (185,42)-(312,115) copied to (7,42) (f_06886); plotter = cleared */
    for (int y = 0; y < LM_H; y++)
        for (int x = 0; x < LM_W; x++) {
            uint8_t c = u->scr[42 + y][x];
            u->panel[2][y][x] = c;
            u->panel[3][y][x] = (x >= 7 && x <= 134) ? u->scr[42 + y][185 + x - 7] : c;
            u->panel[1][y][x] = (x >= 7 && x <= 134) ? 0 : c;
            u->panel[0][y][x] = u->panel[1][y][x];
        }
    for (int i = 0; i < 20; i++) decode_chip(&u->chips[i], i);
    /* the game starts with the right monitor showing the 3D view and an empty left monitor */
    for (int y = 0; y < LM_H; y++) memcpy(&u->scr[42 + y][0], u->panel[0][y], LM_W);
    u->ptr_x = 160; u->ptr_y = 100;
    u->hold_arrow = -1;
    u->sel = -1;
    u->door_kind = -1;
    return 1;
}

/* the cockpit picture of the current style into the screen (the left monitor is drawn every frame) */
void ui_set_background(Game *g)
{
    Ui *u = &g->ui;
    const Image *bg = g->style && u->bg_ami.px ? &u->bg_ami : &u->mainscrn;
    for (int y = 0; y < ORIG_H; y++)
        for (int x = 0; x < ORIG_W; x++) {
            if (y >= 42 && y < 42 + LM_H && x < LM_W) continue;
            uint8_t c = bg->px[y * ORIG_W + x];
            u->scr[y][x] = c == 255 ? 0 : c;
        }
    for (int y = 0; y < LM_H; y++)                  /* empty / plotter left monitor in this style's frame */
        for (int x = 0; x < LM_W; x++) {
            uint8_t c = bg->px[(42 + y) * ORIG_W + x];
            u->panel[0][y][x] = u->panel[1][y][x] = (x >= 7 && x <= 134) ? 0 : (c == 255 ? 0 : c);
        }
}

void ui_message(Game *g, const char *text, int colour)
{
    Ui *u = &g->ui;
    snprintf(u->msg, sizeof u->msg, "%-30.30s", text);   /* f_0195A: pad or cut to 30 */
    u->msg_col = colour;
    u->msg_step = 0;
    u->msg_t = 0;
    printf("[viper] %s\n", text);
}

static void msg_ds(Game *g, int ds_off, int colour) { ui_message(g, exe_str(EXE_DS + ds_off), colour); }

/* The text screens type letter by letter on the bottom line; a finished line moves up by 7 rows.
 * DOS 0x01148: 9 older lines, after END it goes on with the 10th line. Amiga 0x212E2 / 0x2152A: 8 older lines, after
 * the last line it goes on with the first. One letter takes the delay 0x01DF8(1000), about one 18.2 Hz tick
 * (Amiga: 3 of its 50 Hz steps, nearly the same). */
#define TYPE_TICK (1 / 18.2f)
static int ui_text_line(const Ui *u, int i)                  /* the i-th line typed is line ... of the text */
{
    int from = !u->ami && u->text_n > 9 ? 9 : 0;
    return i < u->text_n ? i : from + (i - u->text_n) % (u->text_n - from);
}
void ui_text_start(Game *g, int fg, int bg)
{
    Ui *u = &g->ui;
    ui_message(g, "", 7);                                    /* 0x01B18 clears the message display */
    u->text_fg = fg; u->text_bg = bg;
    u->text_done = 0; u->comm_t = 0; u->text_once = g->gar_state == 3 && fg == 0xF;
    u->view_mode = 2;
}

void ui_update(Game *g, float dt)
{
    Ui *u = &g->ui;
    if (u->msg_step < 5) {                 /* f_019F4: 5 passes, one per timer tick */
        u->msg_t += dt;
        while (u->msg_t >= 0.055f && u->msg_step < 5) { u->msg_t -= 0.055f; u->msg_step++; }
    }
    if (u->answer_t > 0) u->answer_t -= dt;
    if (u->prompt && !u->prompt_was && u->pad_nav) {        /* gamepad: A must answer at once, the pointer starts on YES */
        const Hotspot *y = &u->hs[H_HEADING];
        u->ptr_x = (y->x0 + y->x1) / 2.0f; u->ptr_y = (y->y0 + y->y1) / 2.0f;
        u->nav_x0 = y->x0; u->nav_y0 = y->y0; u->nav_x1 = y->x1; u->nav_y1 = y->y1;
    }
    u->prompt_was = u->prompt;
    if (u->later_n && (u->later_t -= dt) <= 0) {            /* 0x0FB6A waits after each of them */
        ui_message(g, u->later[0], 7);
        memmove(u->later[0], u->later[1], sizeof u->later - sizeof u->later[0]);
        u->later_n--; u->later_t = 2.2f;
    }
    if (u->sel >= H_CUB0 && u->view_mode != 4) u->sel = -1;  /* the cubicles are out of sight */
    if (u->scan_t > 0) u->scan_t -= dt;
    if (u->press_t > 0) u->press_t -= dt;
    if (u->shot_t > 0) u->shot_t -= dt;
    if (u->blast_t > 0) u->blast_t -= dt;
    if (u->flash_t > 0) u->flash_t -= dt;
    if (u->door_kind >= 0) {
        u->door_t += dt;
        if (u->door_dir < 0 && u->door_t > 0.25f) u->door_kind = -1;
    }
    if (u->view_mode == 2 && !u->paused && u->text_n && !(u->text_once && u->text_done >= u->text_n)) {
        u->comm_t += dt;                                    /* one letter per timer tick, an empty line takes no time */
        for (int guard = 0; guard < 64; guard++) {
            float len = (int)strlen(u->text[ui_text_line(u, u->text_done)]) * TYPE_TICK;
            if (u->comm_t < len) break;
            u->comm_t -= len;
            u->text_done++;
            if (u->text_once && u->text_done >= u->text_n) { u->comm_t = 0; break; }
        }
    }
}

static void draw_message(Ui *u)
{
    const int x = 68, y = 7;
    int n = (int)strlen(u->msg);
    int k = u->msg_step >= 5 ? 4 : u->msg_step;         /* pass k shows rows 4-k..4 */
    int col = u->msg_col;
    if (u->ami) col = col == 7 ? 16 + 15 : col == 0xD ? 16 + 13 : col;   /* Amiga: white (as on the real screen), warnings orange */
    fill(u, x, y - 4, x + n * 6 - 1, y, 0);
    for (int i = 0; i < n; i++) glyph(u, x + i * 6, y, (unsigned char)u->msg[i], 4 - k, col);
}

int ui_heading(const Game *g)                   /* 1 N, 2 E, 3 S, 4 W from the free view angle */
{
    float a = g->pl.a / 1.5707963f;               /* 0 = east */
    int q = (int)((a >= 0 ? a + 0.5f : a - 0.5f));
    q = ((q % 4) + 4) % 4;                        /* 0 E, 1 S, 2 W, 3 N */
    static const int map[4] = { 2, 3, 4, 1 };
    return map[q];
}

static void draw_panels(Game *g)
{
    Ui *u = &g->ui;
    char t[16];
    if (g->style) {                     /* Amiga (real screen): "BLDG#" / "FLOOR" black on yellow, the digit yellow (0x1A292) */
        print_at(u, 6, 7, "BLDG#", 16, 16 + 12);
        snprintf(t, sizeof t, "%d", g->fl.building);
        print_at(u, 45, 7, t, 16 + 12, 16);
        print_at(u, 265, 7, "FLOOR", 16, 16 + 12);
        snprintf(t, sizeof t, "%d", g->fl.floor);
        print_at(u, 304, 7, t, 16 + 12, 16);
    } else {
        snprintf(t, sizeof t, "%d", g->fl.building);           /* 0x0ADB8 / 0x0ADF0 */
        print_at(u, 0x2F, 7, t, 0, 7);
        snprintf(t, sizeof t, "%d", g->fl.floor);
        print_at(u, 0x130, 7, t, 0, 7);
    }

    Hotspot *h = H(g, H_HEADING), *c = H(g, H_COORDS);
    if (u->prompt) {                                        /* YES/NO question 0x0A0F4 */
        fill(u, h->x0, h->y0, h->x1, h->y1, 7);
        print_at(u, h->x0 + 8, h->y0 + 5, exe_str(EXE_DS + 0x6DCB), 0, 7);
        fill(u, c->x0, c->y0, c->x1, c->y1, 6);
        print_at(u, c->x0 + 10, c->y0 + 5, exe_str(EXE_DS + 0x6DCF), 0, 6);
    } else {                                                /* heading indicator 0x083FA */
        static const int names[5] = { 0, 0x6C50, 0x6C56, 0x6C5B, 0x6C61 };
        int d = ui_heading(g);
        fill(u, h->x0, h->y0, h->x1, h->y1, 7);
        print_at(u, h->x0 + (d == 2 || d == 4 ? 4 : 1), h->y0 + 5, exe_str(EXE_DS + names[d]), 0, 7);
        /* floor coordinates 0x08236: "XX/YY" (column/row, two digits) in the brown box 1775:0752 */
        int x0 = exe_u16(EXE_FAR + 0x752), y0 = exe_u16(EXE_FAR + 0x754);
        fill(u, x0, y0, exe_u16(EXE_FAR + 0x756), exe_u16(EXE_FAR + 0x758), 6);
        char ct[12];
        snprintf(ct, sizeof ct, "%02d/%02d", (int)g->pl.x % 100, (int)g->pl.y % 100);
        print_at(u, x0 + 1, y0 + 5, ct, 0, 6);
        (void)c;
    }

    /* pause button 0x0831E: magenta while paused, green while running, "PAUSE" in black */
    Hotspot *pb = H(g, H_PAUSE);
    fill(u, pb->x0, pb->y0, pb->x1, pb->y1, u->paused ? 0xD : 10);
    print_at(u, pb->x0 + 1, pb->y0 + 5, exe_str(EXE_DS + 0x6C08), 0, u->paused ? 0xD : 10);

    /* energy / damage gauges: bar as many pixels long as the value (0..131) */
    Hotspot *e = H(g, H_ENERGY), *dm = H(g, H_DAMAGE);
    int ev = (int)(g->pl.energy + 0.5f), dv = (int)(g->pl.damage + 0.5f);
    if (ev > GAUGE_MAX) ev = GAUGE_MAX;
    if (dv > GAUGE_MAX) dv = GAUGE_MAX;
    fill(u, 8, 0x9F, 0x8A, 0xA3, 0);
    if (ev > 0) fill(u, e->x0, e->y0, e->x0 + ev - 1, e->y1, 0xB);
    fill(u, 0xB4, 0x9E, 0x138, 0xA4, 0);
    if (dv > 0) fill(u, dm->x0, dm->y0, dm->x0 + dv - 1, dm->y1, 0xD);

    /* weapon temperature (0x0BB48: grey 7, magenta from 15, yellow above 25) and shield strength
     * (0x0BC30: grey 7), one line per point upward from y 191, columns cleared like the original */
    fill(u, 0x94, 0xA0, 0x9A, 0xC0, 0);
    fill(u, 0xA5, 0xA0, 0xAB, 0xC0, 0);
    int tv = (int)g->pl.weapon_temp;
    for (int i = 1; i <= tv && i < 32; i++) fill(u, 0x95, 0xC0 - i, 0x99, 0xC0 - i, i > 25 ? 0xE : i > 14 ? 0xD : 7);
    for (int i = 1; i <= g->pl.shield && i < 32; i++) fill(u, 0xA6, 0xC0 - i, 0xAA, 0xC0 - i, 7);
    {                                       /* B.U.D. light 0x04D9A: the engaged robot's hit points left */
        int col = 0xB;
        if (g->engaged >= 0 && g->robots[g->engaged].maxhp > 0 && g->robots[g->engaged].hp > 0) {
            int pct = (int)(g->robots[g->engaged].hp * 100 / g->robots[g->engaged].maxhp);
            if (pct < 50) col = 7;
            if (pct < 25) col = 0xD;
        }
        fill(u, 0xFA, 0xB0, 0xFF, 0xC2, col);
    }

    /* short range sensor 0x0B412: nested brackets + centre in the danger colour */
    {
        int c = g->sensor ? g->sensor : 0xB;
        static const int L[12][4] = { { 0x95, 0x41, 0xAA, 0x41 }, { 0x97, 0x43, 0xA8, 0x43 }, { 0x99, 0x45, 0xA6, 0x45 },
            { 0xAC, 0x44, 0xAC, 0x53 }, { 0xAA, 0x46, 0xAA, 0x51 }, { 0xA8, 0x48, 0xA8, 0x4F },
            { 0x95, 0x56, 0xAA, 0x56 }, { 0x97, 0x54, 0xA8, 0x54 }, { 0x99, 0x52, 0xA6, 0x52 },
            { 0x93, 0x44, 0x93, 0x53 }, { 0x95, 0x46, 0x95, 0x51 }, { 0x97, 0x48, 0x97, 0x4F } };
        for (int i = 0; i < 12; i++) fill(u, L[i][0], L[i][1], L[i][2], L[i][3], c);
        fill(u, 0x9B, 0x49, 0xA4, 0x4E, c);
    }

    /* hard disk gauge: 5 bars x = 84 + 10i, 3 px per loaded disk from y 192, colours 6 B 7 D F */
    static const int hdd_col[5] = { 6, 0xB, 7, 0xD, 0xF };
    for (int i = 0; i < 5; i++) {
        fill(u, 0x54 + 10 * i, 0xB2, 0x5A + 10 * i, 0xC0, 0);
        if (g->hdd[i] > 0) fill(u, 0x54 + 10 * i, 0xC1 - g->hdd[i] * 3, 0x5A + 10 * i, 0xC0, hdd_col[i]);
    }

    /* indicator lights (OBJS sprite 9 = on, 8 = off; Amiga 0x180EC: Misc 262,160 on / 246,160 off, 10x19) */
    int on[6] = { u->lmode == 1, u->scan_t > 0, u->weapon_on, g->shield_on, u->lmode == 2 || u->lmode == 4, u->lmode == 3 };
    int ami = u->ami && u->misc_ami.px;
    for (int i = 0; i < 6; i++)
        if (ami) misc_blit(u, on[i] ? 262 : 246, 160, 10, 19, light_pos[i][0], light_pos[i][1]);
        else sprite(u, on[i] ? 9 : 8, light_pos[i][0], light_pos[i][1]);

    /* movement buttons: pressed picture while held (0-3), else normal (4-7)
     * (Amiga 0x17FFC/0x17F04: Misc x 298 pressed / 266 normal, y 0 forward, 17 back, 34 left, 51 right) */
    static const int pressed[4] = { 3, 0, 2, 1 }, ami_y[4] = { 0, 34, 51, 17 };
    for (int i = 0; i < 4; i++) {
        Hotspot *b = H(g, H_FWD + i);
        if (ami) misc_blit(u, u->hold_arrow == i ? 298 : 266, ami_y[i], 22, 17, b->x0, b->y0);
        else sprite(u, u->hold_arrow == i ? pressed[i] : pressed[i] + 4, b->x0, b->y0);
    }
    /* Amiga: the big buttons show their pressed frame for a moment (Misc 208,103, 32x29, h 28 at the bottom) */
    if (ami && u->press_t > 0) {
        static const int hs[6] = { H_DISK, H_PLOTTER, H_SCANNER, H_WEAPON, H_SHIELD, H_CIRCUIT };
        static const int bx[6] = { 18, 18, 71, 217, 270, 270 }, by[6] = { 172, 124, 124, 124, 124, 172 };
        for (int k = 0; k < 6; k++)
            if (u->press_btn == hs[k]) misc_blit(u, 208, 103, 32, by[k] == 172 ? 28 : 29, bx[k], by[k]);
    }

    /* installed weapon and shield on their buttons (0x07B24, 0x07C40). Amiga 0x18F30 / 0x1FF48: first the
     * empty button face Objects (234,73) over the icon printed in Panel, then the item, both at (222,129) /
     * (275,129) with ObjMask */
    if (ami_icons(u)) {
        int x, y;
        blit_mask(u, &u->objs_ami, &u->objm_ami, 234, 73, 22, 17, 222, 129);
        ami_big(weapon_item(g->weapon_level), &x, &y);
        blit_mask(u, &u->objs_ami, &u->objm_ami, x, y, 22, 17, 222, 129);
        blit_mask(u, &u->objs_ami, &u->objm_ami, 234, 73, 22, 17, 275, 129);
        ami_big(shield_item(g->shield_level), &x, &y);
        blit_mask(u, &u->objs_ami, &u->objm_ami, x, y, 22, 17, 275, 129);
    } else {
        item_icon(u, weapon_item(g->weapon_level), H(g, H_WEAPON)->x0 + 2, H(g, H_WEAPON)->y0 + 2);
        item_icon(u, shield_item(g->shield_level), H(g, H_SHIELD)->x0 + 2, H(g, H_SHIELD)->y0 + 2);
    }

    /* holding boxes: the item's icon, the identify text follows the item */
    for (int i = 0; i < 10; i++) {
        Hotspot *b = H(g, H_BOX0 + i);
        fill(u, b->x0, b->y0, b->x1, b->y1, 0);
        item_icon(u, g->inv[i], b->x0, b->y0);
        snprintf(b->name, sizeof b->name, "%s", item_name(g->inv[i]));
        if (u->sel == H_BOX0 + i) frame(u, b->x0, b->y0, b->x1, b->y1, 0xB);
    }
}

/* the cell the Viper stands on, and whether its object can be seen (dark areas need the
 * PHOTON EMITTER (ON) in a holding box: 0x0720C / 0x0B320) */
static int cell_object(Game *g)
{
    int x = (int)g->pl.x, y = (int)g->pl.y;
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return 0;
    int c = g->maze.cell[y][x], code = (c >> 4) & 0x7F, t = c & 15;
    if (t < 2 || t == 3) return 0;              /* 0x0720C: whatever cell the Viper stands in, the rooms too */
    if (code < 1 || code > 0x51 || code == 0x41) return 0;
    return code;                                /* in the dark too: 0x0720C leaves out only the drawing there */
}

static void line(Ui *u, int x0, int y0, int x1, int y1, int c)     /* only straight lines are used */
{
    if (y0 == y1) fill(u, x0 < x1 ? x0 : x1, y0, x0 < x1 ? x1 : x0, y0, c);
    else fill(u, x0, y0 < y1 ? y0 : y1, x0, y0 < y1 ? y1 : y0, c);
}

/* plotter 0x0ABDC: every plotted cell (bit 15, here maze.seen) as a 3x3 symbol centred at
 * (x*3+14, y*3+49), drawn by 0x01C16: walls = green outline (style 1, colour 10), doors = dash across
 * the corridor in the card colour (0x0AD64), corridor/room cells = black block (style 5), objects =
 * brown cross (style 6, colour 6), traps = magenta cross (colour 0xD); only where it is lit (or the
 * photon emitter is on). The Viper: style 7 in white, flashing (manual: FLASHING WHITE). */
static void plot_sym(Ui *u, int cx, int cy, int style, int col)
{
    switch (style) {
    case 1: line(u, cx - 1, cy - 1, cx + 1, cy - 1, col); line(u, cx - 1, cy + 1, cx + 1, cy + 1, col);
            line(u, cx - 1, cy - 1, cx - 1, cy + 1, col); line(u, cx + 1, cy - 1, cx + 1, cy + 1, col); break;
    case 3: line(u, cx - 1, cy, cx + 1, cy, col); break;
    case 4: line(u, cx, cy - 1, cx, cy + 1, col); break;
    case 5: fill(u, cx - 1, cy - 1, cx + 1, cy + 1, col); break;
    case 6: line(u, cx - 1, cy, cx + 1, cy, col); line(u, cx, cy - 1, cx, cy + 1, col); break;
    case 7: u->scr[cy][cx - 1] = (uint8_t)col; u->scr[cy - 1][cx] = (uint8_t)col;
            u->scr[cy + 1][cx] = (uint8_t)col; u->scr[cy][cx + 1] = (uint8_t)col; break;
    }
}
/* Amiga plotter (VX2 0x1B63C, tile choice 0x1B77A): every plotted cell a 3x3 tile of Misc (205, 106 + 3t)
 * at (12 + 3x, 47 + 3y): t 0 wall, 14 floor, 11 object, 12 trap, 13 the Viper, doors 2*(code-0x78), one
 * less when the cell above is a wall */
static void draw_plotter_amiga(Game *g)
{
    Ui *u = &g->ui;
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            if (!g->maze.seen[y][x] || !game_is_lit(g, x, y)) continue;
            int c = g->maze.cell[y][x], ty = c & 15, code = (c >> 4) & 0x7F, t;
            if (ty == 0) continue;
            if (ty == 1) t = 0;
            else if (ty == 3) { t = (code - 0x78) * 2; if (y > 0 && (g->maze.cell[y - 1][x] & 15) == 1) t--; }
            else if (!code) t = 14;
            else t = code >= 0x3B && code < 0x41 ? 12 : 11;
            if (t < 0 || t > 14) t = 14;
            misc_blit(u, 205, 106 + 3 * t, 3, 3, 12 + 3 * x, 47 + 3 * y);
        }
    if (((int)(g->time * 4)) & 1) misc_blit(u, 205, 106 + 3 * 13, 3, 3, 12 + 3 * (int)g->pl.x, 47 + 3 * (int)g->pl.y);
}

static void draw_plotter(Game *g)
{
    Ui *u = &g->ui;
    if (u->ami && u->misc_ami.px) { draw_plotter_amiga(g); return; }
    static const int door_col[5] = { 6, 0xB, 7, 0xD, 0xF };
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            if (!g->maze.seen[y][x] || !game_is_lit(g, x, y)) continue;
            int c = g->maze.cell[y][x], t = c & 15, code = (c >> 4) & 0x7F, style = 5, col = 0;
            if (t == 0) continue;
            if (t == 1) { style = 1; col = 10; }
            else if (t == 3) {
                int l = x > 0 && (g->maze.cell[y][x - 1] & 15) == 2, r = x < MAZE_W - 1 && (g->maze.cell[y][x + 1] & 15) == 2;
                style = l || r ? 4 : 3;
                col = code >= 0x79 && code <= 0x7D ? door_col[code - 0x79] : 6;
            } else if (code && code < 0x52) { style = 6; col = code > 0x3A && code < 0x41 ? 0xD : 6; }
            plot_sym(u, x * 3 + 0xE, y * 3 + 0x31, style, col);
        }
    if (((int)(g->time * 4)) & 1) plot_sym(u, (int)g->pl.x * 3 + 0xE, (int)g->pl.y * 3 + 0x31, 7, 0xF);
}


/* recorder (left monitor mode 4): picture 0x0580C, notes 0x09950 */
static void draw_recorder(Game *g)
{
    Ui *u = &g->ui;
    if (u->ami && u->misc_ami.px) goto notes;            /* Amiga: its own recorder picture (Misc 128,0) */
    fill(u, 7, 0x2A, 0x85, 0x73, 0);
    line(u, 9, 0x2C, 0x7D, 0x2C, 1);  line(u, 9, 0x70, 0x7D, 0x70, 0xF);
    line(u, 9, 0x2A, 0x7D, 0x2A, 3);  line(u, 9, 0x2B, 0x7D, 0x2B, 3);
    line(u, 9, 0x71, 0x7D, 0x71, 3);  line(u, 9, 0x72, 0x7D, 0x72, 3);  line(u, 9, 0x73, 0x7D, 0x73, 3);
    line(u, 9, 0x2D, 9, 0x6F, 2);     line(u, 8, 0x2A, 8, 0x73, 3);     line(u, 7, 0x2A, 7, 0x73, 3);
    const Image *rs = &g->rooms_sheet;                   /* button strip ROOMS (96,118)-(110,191) */
    for (int y = 118; y <= 191; y++)
        for (int x = 96; x <= 110; x++)
            if (rs->px && x < rs->w && y < rs->h) u->scr[42 + y - 118][120 + x - 96] = rs->px[y * rs->w + x];
notes:;
    int c = g->note_cur, n = g->note_n;
    fill(u, 0xB, 0x2D, 0x7C, 0x47, 0);
    if (c > 1) { print_at(u, 0xB, 0x34, g->notes[c - 2][0], 0xE, 0); print_at(u, 0xB, 0x3A, g->notes[c - 2][1], 0xE, 0); }
    if (c > 0) { print_at(u, 0xB, 0x40, g->notes[c - 1][0], 0xE, 0); print_at(u, 0xB, 0x46, g->notes[c - 1][1], 0xE, 0); }
    fill(u, 0xB, 0x49, 0x7C, 0x54, 0);
    if (n > 0) { print_at(u, 0xB, 0x4E, g->notes[c][0], 0xD, 0); print_at(u, 0xB, 0x54, g->notes[c][1], 0xD, 0); }
    fill(u, 0xB, 0x56, 0x7C, 0x6E, 0);
    if (c + 1 < n) { print_at(u, 0xB, 0x5B, g->notes[c + 1][0], 0xE, 0); print_at(u, 0xB, 0x61, g->notes[c + 1][1], 0xE, 0); }
    if (c + 2 < n) { print_at(u, 0xB, 0x67, g->notes[c + 2][0], 0xE, 0); print_at(u, 0xB, 0x6D, g->notes[c + 2][1], 0xE, 0); }
    if (u->ami && u->misc_ami.px) return;
    line(u, 0xB, 0x48, 0x7C, 0x48, 7);
    line(u, 0xB, 0x55, 0x7C, 0x55, 7);
}

static void draw_left_monitor(Game *g)
{
    Ui *u = &g->ui;
    int m = u->lmode;
    for (int y = 0; y < LM_H; y++) memcpy(&u->scr[42 + y][0], u->panel[m == 4 ? 0 : m][y], LM_W);
    if (u->ami && u->misc_ami.px && m >= 2) {     /* Amiga 0x21B9C: Misc (0,74) disk menu, (0,0) board, (128,0) recorder */
        static const int sx[5] = { 0, 0, 0, 0, 128 }, sy[5] = { 0, 0, 74, 0, 0 };
        blit_img(u, &u->misc_ami, sx[m], sy[m], sx[m] + 127, sy[m] + 73, 7, 42);
        if (m == 4) draw_recorder(g);
        if (m == 3 && g->amiga_chips[0][4])       /* chips 0x21C32: table 0x256C8 (dst, src x, src y ok/damaged, w, h) */
            for (int i = 0; i < 13; i++) {
                const int *c = g->amiga_chips[i];
                if (g->chip[i]) misc_blit(u, c[2], g->chip[i] == 1 ? c[3] : c[4], c[5], c[6], c[0], c[1]);
            }
        goto lamps;
    }
    if (m == 4) draw_recorder(g);
    if (m == 1) draw_plotter(g);
    if (m == 3)                                   /* chips per state (0x0C0AC): 1 working, 2 damaged */
        for (int i = 0; i < 13; i++) {
            if (!g->chip[i]) continue;
            /* damaged variant per chip: jump table of 0x0C298 (widths match the sockets) */
            static const int damaged[13] = { 13, 13, 13, 13, 15, 18, 14, 15, 16, 19, 14, 17, 14 };
            const Image *im = &u->chips[g->chip[i] == 2 ? damaged[i] : i];
            draw_chip_img(u, im, H(g, H_CHIP0 + i)->x0, H(g, H_CHIP0 + i)->y1);
        }
lamps:
    /* the two lamps under the monitor (0x7D/0x81, 0x77) are magenta while it shows something */
    for (int k = 0; k < 2; k++) {
        int x0 = k ? 0x81 : 0x7D;
        for (int y = 0x77; y <= 0x78; y++)
            for (int x = x0; x <= x0 + 1; x++)
                u->scr[y][x] = m ? 0xD : (g->style ? u->bg_ami.px : u->mainscrn.px)[y * ORIG_W + x];
    }
}

void ui_compose(Game *g, uint32_t *fb)
{
    Ui *u = &g->ui;
    draw_panels(g);
    draw_left_monitor(g);
    draw_message(u);
    draw_room_panel(g);
    for (int y = 0; y < ORIG_H; y++) {
        int in_view_y = !u->view_mode && y >= VIEW_Y0 && y < VIEW_Y0 + VIEW_H;
        for (int x = 0; x < ORIG_W; x++) {
            if (in_view_y && x >= VIEW_X0 && x < VIEW_X0 + VIEW_W) continue;
            uint32_t c = ega_rgb[u->scr[y][x] & 63];
            if (u->paused) {                     /* paused: the screen turns red (manual) */
                uint32_t l = (((c >> 16) & 0xFF) + ((c >> 8) & 0xFF) + (c & 0xFF)) / 3;
                c = (0x40 + l * 3 / 4) << 16;
            }
            uint32_t *row = fb + (y * UI_SCALE) * SCR_W + x * UI_SCALE;
            for (int j = 0; j < UI_SCALE; j++, row += SCR_W)
                for (int i = 0; i < UI_SCALE; i++) row[i] = c;
        }
    }
}

int ui_in_view(int x, int y)
{
    return x >= VIEW_X0 && x < VIEW_X0 + VIEW_W && y >= VIEW_Y0 && y < VIEW_Y0 + VIEW_H;
}

static void put_px(uint32_t *fb, int x, int y, uint32_t c)
{
    if (x < 0 || y < 0 || x >= ORIG_W || y >= ORIG_H) return;
    uint32_t *row = fb + (y * UI_SCALE) * SCR_W + x * UI_SCALE;
    for (int j = 0; j < UI_SCALE; j++, row += SCR_W)
        for (int i = 0; i < UI_SCALE; i++) row[i] = c;
}

void ui_draw_overlay(Game *g, uint32_t *fb)
{
    Ui *u = &g->ui;
    /* the object on the Viper's cell, shown in the right monitor at hotspot 53 (f_07192) */
    int code = game_is_lit(g, (int)g->pl.x, (int)g->pl.y) ? cell_object(g) : 0;
    if (u->view_mode >= 1 && u->view_mode <= 3) code = 0;    /* floor buttons, text and keypad are painted over it (0x056E0, 0x0FA5E, 0x055B6) */
    Hotspot *o = H(g, H_OBJECT);
    if (code && ami_icons(u) && code <= 0x51) {     /* Amiga 0x1A224: Objects icon with ObjMask */
        int x0, y0; ami_big(code, &x0, &y0);
        for (int y = 0; y < 17; y++)
            for (int x = 0; x < 22; x++)
                if (!u->objm_ami.px || u->objm_ami.px[(y0 + y) * 320 + x0 + x])
                    put_px(fb, o->x0 + x, o->y0 + y, ega_rgb[u->objs_ami.px[(y0 + y) * 320 + x0 + x] & 63]);
    } else if (code) {
        long r = T_ITEMREC + code * 10;
        int x0 = exe_u16(r), y0 = exe_u16(r + 2), x1 = exe_u16(r + 4), y1 = exe_u16(r + 6);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                uint8_t c = u->objs.px[y * u->objs.w + x];
                if (c) put_px(fb, o->x0 + x - x0, o->y0 + y - y0, ega_rgb[c & 63]);
            }
    }
    if (u->view_mode == 4 && u->sel >= H_CUB0 && u->sel < H_CUB0 + 6) {
        int r[4]; ui_cubicle_rect(g, u->sel - H_CUB0, r);
        for (int x = r[0]; x <= r[2]; x++) { put_px(fb, x, r[1], ega_rgb[0xB]); put_px(fb, x, r[3], ega_rgb[0xB]); }
        for (int y = r[1]; y <= r[3]; y++) { put_px(fb, r[0], y, ega_rgb[0xB]); put_px(fb, r[2], y, ega_rgb[0xB]); }
    }
    if (u->sel == H_OBJECT && code) {
        for (int x = o->x0; x <= o->x1; x++) { put_px(fb, x, o->y0, ega_rgb[0xB]); put_px(fb, x, o->y1, ega_rgb[0xB]); }
        for (int y = o->y0; y <= o->y1; y++) { put_px(fb, o->x0, y, ega_rgb[0xB]); put_px(fb, o->x1, y, ega_rgb[0xB]); }
    }
    /* laser shot 0x0B5E8: OBJS shot sprites 5/7/8 (1775:15AA) at the gun (309,115), 2/3 and 1/3 of the way */
    if (u->shot_t > 0) {
        int tx = VIEW_X0 + (int)((u->shot_x + 1) * 0.5f * VIEW_W), ty = VIEW_Y0 + (int)((u->shot_y + 1) * 0.5f * VIEW_H);
        int d1x = (0x135 - tx) / 3, d1y = (0x73 - ty) / 3;
        int pts[3][3] = { { 3, tx + d1x, ty + d1y }, { 2, tx + 2 * d1x, ty + 2 * d1y }, { 0, 0x135, 0x73 } };
        for (int k = 0; k < 3; k++) {
            if (u->ami && u->misc_ami.px) {           /* Amiga 0x18CF0: Misc (212,132) 12x9 at the three points */
                for (int y = 0; y < 9; y++)
                    for (int x = 0; x < 12; x++)
                        if (u->miscm_ami.px[(132 + y) * 320 + 212 + x])
                            put_px(fb, pts[k][1] - 6 + x, pts[k][2] - 4 + y, ega_rgb[u->misc_ami.px[(132 + y) * 320 + 212 + x] & 63]);
                continue;
            }
            long r = EXE_FAR + 0x15AA + pts[k][0] * 8;
            int x0 = exe_u16(r), y0 = exe_u16(r + 2), x1 = exe_u16(r + 4), y1 = exe_u16(r + 6);
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    uint8_t c = u->objs.px[y * u->objs.w + x];
                    if (c) put_px(fb, pts[k][1] - 4 + x - x0, pts[k][2] - 7 + y - y0, ega_rgb[c & 63]);
                }
        }
    }
    /* turbolift / shuttle doors 0x05490: frames 1..3 of 1775:0F92 (ROOMS sheet), bottom-left at the frame-0 rect */
    if (u->door_kind >= 0 && g->rooms_sheet.px && !(g->style && g->door_ami_n[u->door_kind & 1])) {   /* Amiga: game_room_tex */
        int f = u->door_dir > 0 ? 1 + (int)(u->door_t / 0.08f) : 2 - (int)(u->door_t / 0.08f);
        if (f > 3) f = 3;
        if (f >= 1) {
            long r0 = EXE_FAR + 0x0F92 + u->door_kind * 0x20, r = r0 + f * 8;
            int sx0 = exe_u16(r), sy0 = exe_u16(r + 2), sx1 = exe_u16(r + 4), sy1 = exe_u16(r + 6);
            int dx0 = exe_u16(r0) + 1, dy1 = exe_u16(r0 + 6), h = sy1 - sy0 + 1;
            const Image *rs = &g->rooms_sheet;
            for (int y = sy0; y <= sy1; y++)
                for (int x = sx0; x <= sx1; x++) {
                    if (x >= rs->w || y >= rs->h) continue;
                    uint8_t c = rs->px[y * rs->w + x];
                    if (c && c != 255) put_px(fb, dx0 + x - sx0, dy1 - h + 1 + y - sy0, ega_rgb[c & 63]);
                }
        }
    }
    /* mine / disruptor flash (0x0C8A2): the right monitor in one colour for a moment */
    if (u->flash_t > 0)
        for (int y = VIEW_Y0; y < VIEW_Y0 + VIEW_H; y++)
            for (int x = VIEW_X0; x < VIEW_X0 + VIEW_W; x++) put_px(fb, x, y, ega_rgb[u->flash_col & 63]);
    /* hit explosion: BLAST.SDW slice x 32*kind, 32 wide, centred on the hit (0x05EAC / 0x05C7E) */
    if (u->blast_t > 0 && g->blast.px) {
        int tx = VIEW_X0 + (int)((u->shot_x + 1) * 0.5f * VIEW_W), ty = VIEW_Y0 + (int)((u->shot_y + 1) * 0.5f * VIEW_H);
        float sc = u->blast_scale > 1.5f ? 1.5f : u->blast_scale < 0.25f ? 0.25f : u->blast_scale;
        const Image *bl = g->style && g->blast_ami.px ? &g->blast_ami : &g->blast;   /* Amiga: its fireballs */
        int kind = bl == &g->blast ? u->blast_kind : u->blast_kind == 2 ? 0 : 1;   /* Amiga: hot spot = big fireball */
        int w = (int)(32 * sc), h = (int)(bl->h * sc);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int sx = 32 * kind + (int)(x / sc), sy = (int)(y / sc);
                if (sx >= bl->w || sy >= bl->h) continue;
                uint8_t c = bl->px[sy * bl->w + sx];
                int X = tx - w / 2 + x, Y = ty - h / 2 + y;
                if (c && c != 255 && ui_in_view(X, Y)) put_px(fb, X, Y, ega_rgb[c & 63]);
            }
    }
    /* gamepad cockpit mode (port): blinking cyan frame around the selected element */
    if (u->pad_nav && ((int)(g->time * 4) & 1) && u->nav_x1 > u->nav_x0) {
        uint32_t c = ega_rgb[0xB];
        for (int x = u->nav_x0 - 1; x <= u->nav_x1 + 1; x++) { put_px(fb, x, u->nav_y0 - 1, c); put_px(fb, x, u->nav_y1 + 1, c); }
        for (int y = u->nav_y0 - 1; y <= u->nav_y1 + 1; y++) { put_px(fb, u->nav_x0 - 1, y, c); put_px(fb, u->nav_x1 + 1, y, c); }
    }
    /* pointer: arrow, crosshair inside the right monitor while the weapon is armed */
    int px = (int)u->ptr_x, py = (int)u->ptr_y;
    int cross = u->weapon_on && ui_in_view(px, py);
    long gl = T_CURSOR + (cross ? 2 : 1) * 8;
    int ox = cross ? -3 : 0, oy = cross ? -3 : 0;
    for (int r = 0; r < 8; r++) {                 /* stored bottom row first */
        uint8_t b = byte_at(gl + 7 - r);
        for (int k = 0; k < 8; k++)
            if (b & (0x80 >> k)) put_px(fb, px + ox + k, py + oy + r, ega_rgb[15]);
    }
}

int ui_hotspot_at(const Game *g, int x, int y)
{
    const Ui *u = &g->ui;
    int best = -1, area = 1 << 30;                /* the smallest area containing the point */
    for (int i = 0; i < u->nhs; i++) {
        const Hotspot *h = &u->hs[i];
        if (x < h->x0 || x > h->x1 || y < h->y0 || y > h->y1 || h->x1 - h->x0 < 2) continue;
        if (i == 54) continue;                    /* the cell ahead: 0x07E40 never gets there, the monitor is found first */
        /* the left monitor's areas belong to its mode (0x09470 dispatches by mode) */
        if (i >= H_LOAD && i <= H_QUIT && u->lmode != 2) continue;
        if (i == H_RECORDER && u->lmode != 2) continue;
        if (i == H_LMON && u->lmode == 4) continue;
        if (i == H_PLOTDISP && u->lmode != 1) continue;
        if (i >= H_CHIP0 && i < H_CHIP0 + 13 && u->lmode != 3) continue;
        int a = (h->x1 - h->x0 + 1) * (h->y1 - h->y0 + 1);
        if (a < area) { area = a; best = i; }
    }
    return best;
}

static int chip_ok(Game *g, int i) { return g->chip[i] == 1; }

/* left monitor mode buttons (0x08986, 0x08B48, 0x08C4C): the same button switches off again */
static void set_lmode(Game *g, int m)
{
    Ui *u = &g->ui;
    u->lmode = (u->lmode == m || (m == 2 && u->lmode == 4)) ? 0 : m;
}

/* object handling 0x0720C: first click selects (cyan frame), second click on the same object uses
 * it (double click), on another holding box or the floor moves/swaps it */
static int *slot_ref(Game *g, int h, int *cellbuf)
{
    if (h >= H_BOX0 && h < H_BOX0 + 10) return &g->inv[h - H_BOX0];
    if (h >= H_CUB0 && h < H_CUB0 + 6) return &g->fl.slots[h - H_CUB0];
    if (h == H_OBJECT) {
        int x = (int)g->pl.x, y = (int)g->pl.y;
        *cellbuf = (g->maze.cell[y][x] >> 4) & 0x7F;
        return cellbuf;
    }
    return NULL;
}

static void store_floor(Game *g, int code)
{
    int x = (int)g->pl.x, y = (int)g->pl.y;
    uint16_t c = g->maze.cell[y][x];
    if (code == 0x22) code = 0x21;                          /* 0x0720C: a lamp on the floor is off */
    g->maze.cell[y][x] = (uint16_t)((c & ~0x7F0) | (code & 0x7F) << 4);
}

static void object_click(Game *g, int h)
{
    Ui *u = &g->ui;
    int cb = 0, cb2 = 0;
    if (u->sel < 0) {
        int *s = slot_ref(g, h, &cb);
        int code = h == H_OBJECT ? cell_object(g) : (s ? *s : 0);
        if (code > 0) { u->sel = h; ui_message(g, item_name(code), 7); }   /* port: the name on selecting */
        return;
    }
    int src = u->sel;
    u->sel = -1;
    if (h == src && h >= H_CUB0) return;                    /* 0x0754C: what lies in a storage cubicle can only be moved */
    if (h == src) {                                         /* double click: use */
        int *s = slot_ref(g, src, &cb);
        if (!s || *s <= 0) return;
        g->use_slot = src;
        int nv = game_use_item(g, *s);                      /* 0 used up, other code = swapped */
        if (src == H_OBJECT) store_floor(g, nv); else *s = nv;
        return;
    }
    int *a = slot_ref(g, src, &cb), *b = slot_ref(g, h, &cb2);
    if (!a || !b) return;                                   /* clicked elsewhere: selection dropped */
    if (h == H_OBJECT) {                                    /* drop on the floor, of a room too (0x0720C) */
        int t = g->maze.cell[(int)g->pl.y][(int)g->pl.x] & 15;
        if (t < 2 || t == 3) return;
    }
    int va = *a, vb = *b;
    if (src == H_OBJECT) store_floor(g, vb); else *a = vb;
    if (h == H_OBJECT) store_floor(g, va); else *b = va;
    game_sound(g, SND_OBJECT);                              /* 0x0BFF2 in object_click */
}

void ui_answer(Game *g, int yes)
{
    Ui *u = &g->ui;
    int p = u->prompt;
    u->prompt = 0; u->answer_t = 0.6f;
    if ((p == 4 || p == 5) && u->door_kind >= 0) { u->door_dir = -1; u->door_t = 0; }   /* doors close (0x05490 2, 1) */
    if (p == 1) {
        if (!yes) msg_ds(g, 0x6D22, 7);                    /* LOAD ABORTED. */
        else if (game_load(g)) msg_ds(g, 0x6CF3, 7);       /* SAVED GAME LOADED. */
        else msg_ds(g, 0x6D06, 7);                         /* NO SAVED GAME ON THIS DISK. */
    } else if (p == 2) {
        if (!yes) msg_ds(g, 0x6D6E, 7);                    /* SAVE ABORTED. */
        else if (game_save(g)) msg_ds(g, 0x6D52, 7);       /* GAME SAVED. */
        else msg_ds(g, 0x69CD, 7);                         /* ERROR IN SAVE */
    } else if (p == 3) {
        if (yes) g->quit = 1;
        else msg_ds(g, 0x6D91, 7);                         /* QUIT ABORTED. */
    } else if (p >= 4 && yes) {
        game_room_yes(g, p);
    }
}

/* turbolift floor panel (0x056E0 / 0x0CC0A): ROOMS.SDW (72,118)-(95,177) on cyan in the right monitor,
 * 5 buttons at 1775:0180; choosing a floor rides there ("DESCENDING/ASCENDING TO FLOOR# n") */
#define T_LIFTBTN (EXE_FAR + 0x0180)
void ui_lift_choose(Game *g, int f)                /* f = 0..4 */
{
    Ui *u = &g->ui;
    u->view_mode = 0;
    if (f + 1 == g->fl.floor) return;
    char t[40];
    snprintf(t, sizeof t, "%s%d", f + 1 > g->fl.floor ? "DESCENDING TO FLOOR# " : "ASCENDING TO FLOOR# ", f + 1);
    snd_effect(SND_LIFT);                                   /* 0x0F1CE: lift sound while it moves */
    game_asound(g, 0x0C); game_asound(g, -0x0E);            /* Amiga 0x1EF8C: doors, arrival */
    game_change_floor(g, (g->fl.building - 1) * 5 + f, t);
}

void ui_keypad_key(Game *g, int ch)
{
    Ui *u = &g->ui;
    if (u->view_mode != 3) return;
    int n = (int)strlen(u->keypad);
    if (ch >= '0' && ch <= '9' && n < 5) {
        u->keypad[n] = (char)ch; u->keypad[n + 1] = 0;
        game_asound(g, 0x23);                                /* Amiga 0x209A2: a key */
        return;
    }
    if (ch != '\r') return;
    /* 0x0F7BA: compare with the combination of this floor's storage room ("NULL" if none found yet) */
    const char *want = g->floor < g->combo_n ? g->combo[g->floor] : "NULL";
    if (!strcmp(u->keypad, want)) {
        g->storage_open[g->floor] = 1;
        game_asound(g, 0x31);                                /* Amiga 0x20934 (the hum stops with it) */
        msg_ds(g, 0x799A, 7);                                /* FORCE FIELD DEACTIVATED. */
        u->view_mode = 4;
    } else {
        msg_ds(g, 0x79B2, 7);                                /* COMBINATION INCORRECT. */
        game_asound(g, 0x11);                                /* Amiga 0x2094C */
        u->view_mode = 0;
    }
}

static int in_rect(long r, int x, int y)
{
    return x >= exe_u16(r) && x <= exe_u16(r + 4) && y >= exe_u16(r + 2) && y <= exe_u16(r + 6);
}

/* lift buttons: DOS table, or (Amiga style) the Amiga close-up's buttons (0x1EF8C tests x 293-301,
 * y 50 + 11i) and keys (0x208C8 tests x 237 + 11c, y 62 + 11r: the DOS keys 9 px further right, 1 px higher) */
static int ami_closeup(const Ui *u) { return u->ami && u->closeup_ami.px; }
static void lift_rect(const Ui *u, int i, int r[4])
{
    if (ami_closeup(u)) { r[0] = 293; r[1] = 50 + 11 * i; r[2] = 301; r[3] = 58 + 11 * i; return; }
    long t = T_LIFTBTN + i * 8;
    r[0] = exe_u16(t); r[1] = exe_u16(t + 2); r[2] = exe_u16(t + 4); r[3] = exe_u16(t + 6);
}
static void key_rect(const Ui *u, int i, int r[4])         /* i: '0'..'9' = 0..9, 10 = Enter */
{
    long t = T_KEYS + i * 8;
    r[0] = exe_u16(t); r[1] = exe_u16(t + 2); r[2] = exe_u16(t + 4); r[3] = exe_u16(t + 6);
    if (ami_closeup(u)) { r[0] += 9; r[2] += 9; r[1]--; r[3]--; }
}
/* an Amiga close-up (0x17778, 0x177D0: quadrant q of Closeup.gfx). The blit goes to x 176 with both shifts at 8 and
 * the last word masked to 2 px: columns 0..129 of the picture fill the monitor from x 184 to 313 */
static void draw_closeup(Ui *u, int q)
{
    int qx = (q & 1) * 144, qy = (q >> 1) * 76;
    for (int y = 41; y <= 116; y++)
        for (int x = 184; x <= 313; x++) u->scr[y][x] = u->closeup_ami.px[(qy + y - 41) * 320 + qx + x - 184];
}

/* text in the Amiga's own small letters (0x20F4A; they stand below the pictures of Closeup.gfx), y = top row */
static void print_ami(Ui *u, int x, int y, const char *s, int n, int c)
{
    for (int i = 0; i < n && s[i]; i++, x += 6) {
        int ch = (unsigned char)s[i] - 32;
        if (ch <= 0 || ch > 63) continue;
        for (int r = 0; r < 6; r++)
            for (int k = 0; k < 6; k++)
                if (u->closeup_ami.px[((ch < 32 ? 155 : 163) + r) * 320 + (ch & 31) * 8 + k] != 16) u->scr[y + r][x + k] = (uint8_t)(16 + c);
    }
}

/* the text of a communication or terminal room: the line being typed and the older ones above it */
static void draw_text_screen(Ui *u)
{
    if (!u->text_n) return;
    int ami = ami_closeup(u), typed = (int)(u->comm_t / TYPE_TICK) + 1, old = u->text_done - 1;
    if (ami && u->text_bg == 9) fill(u, 188, 45, 309, 110, 16 + 9);                     /* terminal 0x21448: the same picture in blue */
    for (int k = 0; k < (ami ? 8 : 9) && old >= 0; k++) {
        if (ami && old < k) break;
        int l = ami ? ui_text_line(u, old - k) : ui_text_line(u, old) - k;
        if (l < 0) break;
        if (ami) print_ami(u, 189, 97 - 7 * k, u->text[l], 20, u->text_fg);
        else print_glyph_line(u, 190, 105 - 7 * k, u->text[l], u->text_fg);
    }
    if (old + 1 >= u->text_n && u->text_once) return;
    char line[24];
    snprintf(line, sizeof line, "%.*s", typed, u->text[ui_text_line(u, old + 1)]);
    if (ami) print_ami(u, 189, 104, line, 20, u->text_fg);
    else print_glyph_line(u, 190, 112, line, u->text_fg);
}

/* 0x03F1E: an open storage room shows its six cubicles on the room picture, which stands at (217,60) in its own size.
 * The port puts them into the picture itself, so they are in their place at every size. */
void ui_store_picture(Game *g)
{
    Ui *u = &g->ui;
    g->store_tex.w = g->comp_tex.w = 0;
    if (g->gar_state >= 2 && !g->style) {                    /* 0x052BC: five bars on the computer's screen, (242..256, 69..83); DOS only */
        static const uint8_t col[5] = { 6, 0xB, 7, 0xD, 0xF };
        const Image *c = game_room_tex(g, 10);
        if (c && c->px && c->w * c->h <= (int)sizeof g->comp_px && c->w > 38 && c->h > 23) {
            memcpy(g->comp_px, c->px, (size_t)c->w * c->h);
            for (int b = 0; b < 5; b++) for (int y = 69 - 60; y <= 83 - 60; y++) for (int x = 0; x < 2; x++) g->comp_px[y * c->w + 242 - 217 + 3 * b + x] = col[b];
            g->comp_tex = *c; g->comp_tex.px = g->comp_px;
        }
    }
    if (!g->storage_open[g->floor]) return;
    const Image *rt = game_room_tex(g, 9);
    if (!rt || !rt->px || rt->w * rt->h > (int)sizeof g->store_px) return;
    memcpy(g->store_px, rt->px, (size_t)rt->w * rt->h);
    for (int i = 0; i < 6; i++) {
        long r = T_CUBICLE + i * 10;
        int x0 = exe_u16(r) - 217, y0 = exe_u16(r + 2) - 60, code = g->fl.slots[i], sx = 0, sy = 0;
        int ami = ami_icons(u) && code <= 0x51, have = code > 0 && code < 0x57;
        const Image *im = ami ? &u->objs_ami : &u->objs;
        if (have && ami) ami_small(code, &sx, &sy);
        else if (have) { sx = exe_u16(T_SMALL + code * 8); sy = exe_u16(T_SMALL + code * 8 + 2); }
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 10; x++) {
                if (x0 + x < 0 || y0 + y < 0 || x0 + x >= rt->w || y0 + y >= rt->h) continue;
                g->store_px[(y0 + y) * rt->w + x0 + x] = have && sx + x < im->w && sy + y < im->h ? im->px[(sy + y) * im->w + sx + x] : 0;
            }
    }
    g->store_tex = *rt; g->store_tex.px = g->store_px;
}
void ui_cubicle_rect(const Game *g, int i, int r[4])
{
    for (int k = 0; k < 4; k++) r[k] = exe_u16(T_CUBICLE + i * 10 + k * 2);
    if (g->classic) return;
    r[0] = 185 + 2 * (r[0] - 217); r[2] = 186 + 2 * (r[2] - 217); r[1] = 41 + 2 * (r[1] - 60); r[3] = 42 + 2 * (r[3] - 60);
}
static int cubicle_at(const Game *g, int x, int y)
{
    for (int i = 0; i < 6; i++) { int r[4]; ui_cubicle_rect(g, i, r); if (x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]) return i; }
    return -1;
}

static void draw_room_panel(Game *g)
{
    Ui *u = &g->ui;
    if (!u->view_mode) return;
    if (ami_closeup(u) && u->view_mode != 4) {
        static const int quad[4] = { 0, 3, 2, 0 };
        draw_closeup(u, quad[u->view_mode]);
        if (u->view_mode == 1) { int r[4]; lift_rect(u, u->lift_sel, r); frame(u, r[0] - 1, r[1] - 1, r[2] + 1, r[3] + 1, 16 + 12); }
        if (u->view_mode == 3) print_ami(u, 231, 51, u->keypad, 5, 14);         /* the keypad's display 0x209C0 */
        if (u->view_mode == 2) draw_text_screen(u);
        return;
    }
    fill(u, 0xB8, 0x29, 0x139, 0x74, 0);                  /* black frame */
    if (u->view_mode == 1) {
        fill(u, 0xB9, 0x2A, 0x138, 0x73, 3);
        /* the panel sheet is ROOMS.SDW, loaded by render state; copied via the room texture image */
        const Image *rs = &g->rooms_sheet;
        for (int y = 118; y <= 177; y++)
            for (int x = 72; x <= 95; x++)
                if (rs->px && x < rs->w && y < rs->h) u->scr[49 + y - 118][240 + x - 72] = rs->px[y * rs->w + x];
        long r = T_LIFTBTN + u->lift_sel * 8;
        frame(u, exe_u16(r), exe_u16(r + 2), exe_u16(r + 4), exe_u16(r + 6), 7);
    } else if (u->view_mode == 3) {                      /* storage keypad 0x055B6: ROOMS (0,118)-(71,188) */
        fill(u, 0xB9, 0x2A, 0x138, 0x73, 3);
        const Image *rs = &g->rooms_sheet;
        for (int y = 118; y <= 188; y++)
            for (int x = 0; x <= 71; x++)
                if (rs->px && x < rs->w && y < rs->h) u->scr[44 + y - 118][208 + x] = rs->px[y * rs->w + x];
        print_at(u, 228, 55, u->keypad, 0xD, 0);          /* typed digits 0x0F869 */
    } else if (u->view_mode == 4) {                      /* storage cubicles: the room picture doubled, as the 3D view shows it */
        const Image *rt = game_room_tex(g, 9);           /* (the classic view draws it itself, at its original size) */
        for (int y = 0; y < 76; y++)
            for (int x = 0; x < 128; x++) u->scr[41 + y][185 + x] = rt->px[(y / 2) * rt->w + x / 2];
    } else if (u->view_mode == 2) {                      /* communication / terminal text */
        fill(u, 0xB9, 0x2A, 0x138, 0x73, u->text_bg);
        draw_text_screen(u);
    }
}


/* gamepad: the D-pad jumps the pointer to the next clickable thing in that direction (buttons, holding
 * boxes, chips, menu items, YES/NO, keypad keys, cubicles, lift buttons, recorder buttons) */
void ui_pad_nav(Game *g, int dx, int dy)
{
    Ui *u = &g->ui;
    float pts[96][2];
    int rc[96][4];
    int n = 0;
#define ADD_RECT(x0, y0, x1, y1) do { if (n < 96) { pts[n][0] = ((x0) + (x1)) / 2.0f; pts[n][1] = ((y0) + (y1)) / 2.0f; \
                                     rc[n][0] = (x0); rc[n][1] = (y0); rc[n][2] = (x1); rc[n][3] = (y1); n++; } } while (0)
#define ADD_TAB(base, i, stride) ADD_RECT(exe_u16((base) + (i) * (stride)), exe_u16((base) + (i) * (stride) + 2), \
                                          exe_u16((base) + (i) * (stride) + 4), exe_u16((base) + (i) * (stride) + 6))
    if (u->prompt) {
        Hotspot *a = H(g, H_HEADING), *b = H(g, H_COORDS);
        ADD_RECT(a->x0, a->y0, a->x1, a->y1); ADD_RECT(b->x0, b->y0, b->x1, b->y1);
    } else if (u->view_mode == 1) {
        for (int i = 0; i < 5; i++) { int r[4]; lift_rect(u, i, r); ADD_RECT(r[0], r[1], r[2], r[3]); }
    } else if (u->view_mode == 3) {
        for (int i = 0; i < 11; i++) { int r[4]; key_rect(u, i, r); ADD_RECT(r[0], r[1], r[2], r[3]); }
    } else {
        if (u->view_mode == 4) for (int i = 0; i < 6; i++) { int r[4]; ui_cubicle_rect(g, i, r); ADD_RECT(r[0], r[1], r[2], r[3]); }
        if (u->lmode == 4) for (int i = 0; i < 5; i++) ADD_TAB(T_RECBTN, i, 10);
        for (int i = 0; i < u->nhs; i++) {
            const Hotspot *h = &u->hs[i];
            int cx = (h->x0 + h->x1) / 2, cy = (h->y0 + h->y1) / 2;
            if (h->x1 - h->x0 < 2 || ui_hotspot_at(g, cx, cy) != i) continue;   /* hidden in this mode */
            if (i == H_LMON || i == H_PLOTDISP || i == 54) continue;             /* display areas */
            if (i == H_OBJECT && !cell_object(g) && u->sel < 0) continue;        /* empty floor window: only to put the chosen thing down */
            if (u->view_mode == 4 && i == H_RMON) continue;
            ADD_RECT(h->x0, h->y0, h->x1, h->y1);
        }
    }
#undef ADD_TAB
#undef ADD_RECT
    float px = u->ptr_x, py = u->ptr_y, best = 1e9f;
    int bi = -1;
    if (!dx && !dy) {                            /* (0,0): the element nearest to the pointer */
        for (int i = 0; i < n; i++) {
            float vx = pts[i][0] - px, vy = pts[i][1] - py, d = vx * vx + vy * vy;
            if (d < best) { best = d; bi = i; }
        }
    } else
        for (int i = 0; i < n; i++) {
            float vx = pts[i][0] - px, vy = pts[i][1] - py;
            float along = vx * dx + vy * dy, side = fabsf(vx * dy - vy * dx);
            if (along < 1.0f) continue;
            float score = along + 2.5f * side;
            if (score < best) { best = score; bi = i; }
        }
    if (bi >= 0) {
        u->ptr_x = pts[bi][0]; u->ptr_y = pts[bi][1];
        u->nav_x0 = rc[bi][0]; u->nav_y0 = rc[bi][1]; u->nav_x1 = rc[bi][2]; u->nav_y1 = rc[bi][3];
        int h = ui_hotspot_at(g, (int)u->ptr_x, (int)u->ptr_y), code = 0;   /* an object there: its name */
        if (h >= H_BOX0 && h < H_BOX0 + 10) code = g->inv[h - H_BOX0];
        if (h == H_OBJECT) code = cell_object(g);
        int cub = u->view_mode == 4 ? cubicle_at(g, (int)u->ptr_x, (int)u->ptr_y) : -1;
        if (cub >= 0) code = g->fl.slots[cub];
        if (code > 0 && (dx || dy)) ui_message(g, item_name(code), 7);
    }
}

/* gamepad cockpit mode (port): enter / leave, and the sticks while it is on: the left stick steps from
 * element to element like the D-pad (with repeat), the right stick moves the pointer freely (the frame then
 * marks the element under it) */
void ui_cockpit_mode(Game *g, int on)
{
    Ui *u = &g->ui;
    if (on && !u->pad_nav) {
        if (ui_in_view((int)u->ptr_x, (int)u->ptr_y) && u->view_mode != 3 && u->view_mode != 4) { u->ptr_x = 160; u->ptr_y = 100; }
        u->pad_nav = 1;
        ui_pad_nav(g, 0, 0);
    } else if (!on) u->pad_nav = 0;
}

void ui_cockpit_sticks(Game *g, float lx, float ly, float rx, float ry, float dt)
{
    Ui *u = &g->ui;
    static int last_dir;
    static float repeat_t;
    int dir = 0;                                 /* 1 right, 2 left, 3 down, 4 up */
    if (fabsf(lx) > 0.6f || fabsf(ly) > 0.6f) dir = fabsf(lx) > fabsf(ly) ? (lx > 0 ? 1 : 2) : (ly > 0 ? 3 : 4);
    repeat_t -= dt;
    if (dir && (dir != last_dir || repeat_t <= 0)) {
        ui_pad_nav(g, dir == 1 ? 1 : dir == 2 ? -1 : 0, dir == 3 ? 1 : dir == 4 ? -1 : 0);
        repeat_t = dir != last_dir ? 0.35f : 0.18f;
    }
    last_dir = dir;
    if (rx || ry) {
        u->ptr_x += rx * 160 * dt; u->ptr_y += ry * 160 * dt;
        if (u->ptr_x < 0) u->ptr_x = 0;
        if (u->ptr_y < 0) u->ptr_y = 0;
        if (u->ptr_x > ORIG_W - 1) u->ptr_x = ORIG_W - 1;
        if (u->ptr_y > ORIG_H - 1) u->ptr_y = ORIG_H - 1;
        int h = ui_hotspot_at(g, (int)u->ptr_x, (int)u->ptr_y);
        if (h >= 0 && h != H_RMON && h != H_LMON) {
            u->nav_x0 = u->hs[h].x0; u->nav_y0 = u->hs[h].y0; u->nav_x1 = u->hs[h].x1; u->nav_y1 = u->hs[h].y1;
        } else u->nav_x1 = u->nav_x0;            /* no frame: free aiming in a monitor */
    }
}

void ui_click(Game *g, int x, int y, int button)
{
    Ui *u = &g->ui;
    int h = ui_hotspot_at(g, x, y);
    if (u->paused) { u->paused = 0; return; }               /* 0x0831E: PRESS MOUSE BUTTON TO CONTINUE, whatever it points at */
    if (u->prompt) {                                        /* YES/NO boxes */
        if (h == H_HEADING) ui_answer(g, 1);
        else if (h == H_COORDS) ui_answer(g, 0);
        return;
    }
    if (u->view_mode == 1 && button == 1) {                /* turbolift floor buttons */
        for (int i = 0; i < 5; i++) {
            int r[4]; lift_rect(u, i, r);
            if (x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]) {
                u->lift_sel = i;
                ui_lift_choose(g, i);
                return;
            }
        }
        if (ui_in_view(x, y)) return;
    }
    if (u->view_mode == 2 && button == 1 && ui_in_view(x, y)) { u->view_mode = 0; return; }
    if (u->view_mode == 3 && ui_in_view(x, y)) {          /* keypad keys */
        static const char keys[11] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '\r' };
        for (int i = 0; i < 11; i++) {
            int r[4]; key_rect(u, i, r);
            if (x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]) { ui_keypad_key(g, keys[i]); return; }
        }
        return;
    }
    if (!u->view_mode && g->classic && game_store_here(g) && ui_in_view(x, y) && cubicle_at(g, x, y) >= 0) u->view_mode = 4;      /* 0x0F692: at once */
    if (u->view_mode == 4 && ui_in_view(x, y)) {          /* cubicles: move / identify */
        int i = cubicle_at(g, x, y);
        if (i >= 0) {
            if (button == 3) ui_message(g, item_name(g->fl.slots[i]), 7);
            else object_click(g, H_CUB0 + i);
            return;
        }
        if (button == 1 && u->sel < 0) u->view_mode = 0;
        return;
    }
    if (u->lmode == 4 && x < 136 && y >= 42 && y <= 115) { /* recorder buttons 0x09842 */
        for (int i = 0; i < 5; i++)
            if (in_rect(T_RECBTN + i * 10, x, y)) {
                if (button == 3) { ui_message(g, exe_str(EXE_DS + exe_u16(T_RECBTN + i * 10 + 8)), 7); return; }
                static const int step[5] = { 5, 1, 0, -1, -5 };
                if (i == 2) {                                 /* delete the current note 0x09B60 */
                    if (g->note_n > 0) {
                        for (int k = g->note_cur; k < g->note_n - 1; k++) memcpy(g->notes[k], g->notes[k + 1], sizeof g->notes[k]);
                        g->note_n--;
                        if (g->note_cur >= g->note_n && g->note_cur > 0) g->note_cur--;
                    }
                } else {
                    g->note_cur += step[i];
                    if (g->note_cur > g->note_n - 1) g->note_cur = g->note_n - 1;
                    if (g->note_cur < 0) g->note_cur = 0;
                }
                return;
            }
    }
    if (h < 0) return;
    if (button == 3 && h == H_RMON && game_room_type(g)) {  /* identify a room: its name (0x094C4) */
        ui_message(g, exe_str(EXE_DS + exe_u16(EXE_FAR + 0xEBE + game_room_type(g) * 10)), 7);
        if (u->lmode == 4) game_add_note(g, 0);           /* recorder open: noted with coordinates */
        return;
    }
    if (button == 3 && h == H_OBJECT && cell_object(g) && u->lmode == 4) {
        ui_message(g, item_name(cell_object(g)), 7);
        game_add_note(g, 2);
        return;
    }
    if (button == 3) {                                      /* identify */
        if (h == H_OBJECT && cell_object(g)) ui_message(g, item_name(cell_object(g)), 7);
        else if (h >= H_BOX0 && h < H_BOX0 + 10) ui_message(g, item_name(g->inv[h - H_BOX0]), 7);
        else if (h != H_OBJECT || !ui_in_view(x, y)) ui_message(g, u->hs[h].name, 7);
        else ui_message(g, u->hs[H_RMON].name, 7);
        return;
    }
    if (u->sel >= 0 && !((h >= H_BOX0 && h < H_BOX0 + 10) || (h == H_OBJECT && cell_object(g)) || h >= H_CUB0 ||
                         (h == H_OBJECT && u->sel != H_OBJECT))) {
        u->sel = -1;                                        /* any other click drops the selection */
    }
    if (h == H_WEAPON || h == H_SHIELD || h == H_PLOTTER || h == H_SCANNER || h == H_DISK || h == H_CIRCUIT ||
        h == H_RECORDER)
        game_sound(g, SND_CLICK);                           /* 0x0C064: 220 Hz, 2 ticks */
    if (h == H_WEAPON || h == H_SHIELD || h == H_PLOTTER || h == H_SCANNER || h == H_DISK || h == H_CIRCUIT) {
        u->press_btn = h; u->press_t = 0.18f;               /* Amiga: pressed frame (0x17FFC) */
    }
    switch (h) {
    case H_FWD: case H_LEFT: case H_RIGHT: case H_BACK:
        u->hold_arrow = h - H_FWD;
        break;
    case H_WEAPON:                                          /* 0x08D42: needs the weapon element */
        if (!chip_ok(g, 11)) break;
        u->weapon_on = !u->weapon_on;
        game_asound(g, u->weapon_on ? 0x17 : 0x13);         /* Amiga 0x199F6 / 0x19A22 */
        msg_ds(g, u->weapon_on ? 0x6C98 : 0x6C81, 7);
        break;
    case H_SHIELD:                                          /* 0x0924E: needs the shield element */
        if (!chip_ok(g, 8)) break;
        if (!g->shield_on && g->pl.energy < 14) break;
        g->shield_on = !g->shield_on;
        game_asound(g, g->shield_on ? 0x26 : 0x13);         /* Amiga 0x19A92 / 0x19ABE */
        msg_ds(g, g->shield_on ? 0x6CCB : 0x6CBF, 7);
        break;
    case H_PLOTTER:                                         /* 0x08986: needs the plotter module */
        if (chip_ok(g, 9)) { set_lmode(g, 1); game_asound(g, 0x13); if (u->lmode == 1) game_plot(g, (int)g->pl.x, (int)g->pl.y, 1); }
        break;
    case H_SCANNER:                                         /* 0x08AA0: scanner module + plotter on */
        if (chip_ok(g, 12) && u->lmode == 1) {
            game_plot(g, (int)g->pl.x, (int)g->pl.y, 5);
            u->scan_t = 0.4f;
            game_asound(g, 0x23);                           /* Amiga 0x19992 */
            msg_ds(g, 0x6C74, 7);                           /* AREA SCANNED */
            game_energy_use(g, 2);
        }
        break;
    case H_ENERGY: case H_DAMAGE: {                         /* 0x0B876, 0x0B8E6: LEVEL AT n % */
        char t[40]; int v = (int)(h == H_ENERGY ? g->pl.energy : g->pl.damage);
        snprintf(t, sizeof t, "%s%d%s", exe_str(EXE_DS + (h == H_ENERGY ? 0x6F17 : 0x6F2A)), v * 100 / GAUGE_MAX, exe_str(EXE_DS + (h == H_ENERGY ? 0x6F28 : 0x6F3B)));
        ui_message(g, t, 7);
        break;
    }
    case H_DISK: set_lmode(g, 2); game_asound(g, 0x13); break;           /* Amiga 0x21BC2 */
    case H_CIRCUIT: set_lmode(g, 3); game_asound(g, 0x13); break;
    case H_BLDG: g->style_req = 1; break;                   /* port: DOS/Amiga style (the only way by touch) */
    case H_HEADING:                                         /* port 1.1: classic view on/off */
        if (u->answer_t > 0) break;                         /* YES clicked twice */
        game_set_classic(g, !g->classic);
        g->classic_changed = 1;
        ui_message(g, g->classic ? "CLASSIC VIEW: STEPS AND ORIGINAL PICTURES" : "3D VIEW", 7);
        break;
    case H_PAUSE:
        u->paused = !u->paused;
        if (u->paused) msg_ds(g, 0x6C0E, 7);              /* PRESS MOUSE BUTTON TO CONTINUE */
        break;
    case H_LOAD: case H_SAVE: case H_QUIT: case H_RECORDER:
        if (u->lmode != 2) { ui_message(g, u->hs[h].name, 7); break; }
        if (h == H_LOAD) { u->prompt = 1; msg_ds(g, 0x6CD5, 7); }    /* LOAD A PREVIOUSLY SAVED GAME. */
        if (h == H_SAVE) { u->prompt = 2; msg_ds(g, 0x6D30, 7); }    /* SAVE CURRENT GAME? */
        if (h == H_QUIT) { u->prompt = 3; msg_ds(g, 0x6D7C, 7); }    /* QUIT WITHOUT SAVING? */
        if (h == H_RECORDER) u->lmode = 4;                            /* recorder 0x09452 */
        break;
    case H_OBJECT:
        if (cell_object(g) || u->sel >= 0) { object_click(g, h); break; }
        /* no object there: it is the right monitor */
        /* fall through */
    case H_RMON:
        if (!u->weapon_on && game_room_type(g)) game_room_activate(g);
        break;
    default:
        if (h >= H_BOX0 && h < H_BOX0 + 10) { object_click(g, h); break; }
        if (h >= H_CHIP0 && h < H_CHIP0 + 13 && u->lmode == 3) { ui_message(g, u->hs[h].name, 7); break; }
        break;
    }
}

void ui_release(Game *g) { g->ui.hold_arrow = -1; }
