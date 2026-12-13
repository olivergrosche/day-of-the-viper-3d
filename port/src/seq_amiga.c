/* seq_amiga.c – the Amiga version's intro (program IX2), rebuilt for the Amiga style (F9).
 * IX2 runs a timer list (0x10906 schedule, 0x1092E reschedule, 0x10958 tick at 50 Hz) whose callbacks
 * draw the scenes; they are translated one by one below (addresses = IX2 flat image, base 0x10000):
 *   state 0  0x11348..0x11806  stars: "ACCOLADE presents", "A Mark Wallace Production" (green fade),
 *            then until a click: title (Main.gfx) with captions in turn
 *   state 1  0x1181C..0x119B2  "Somewhere in the Targan System", stars scroll, the ship flies through
 *   state 2  0x11A8A..0x11B4A  cockpit (Panel2), "WARNING!  SYSTEM FAILURE!" blinking, damage report typed
 *   (state 3/4 = the copy protection with the slide rule: skipped like in the DOS port)
 *   state 5  0x11EF0..0x12242  "INCOMING MESSAGE FOR SLS DEFIANCE", briefing pages typed, the maps of
 *            Parin and the main complex zooming in and out (Other.gfx)
 * The endings are the programs EX2 (end states 1/2: failure or Gar destroyed; 0x10FFC..0x110F6: message
 * blinking, the text, "PLAY AGAIN ?" with YES/NO, End.snd looping) and WX2 (state 3, the win; 0x112AC..
 * 0x1154A: debriefing in two pages with the medal, stars, the ship flies away, THE END).
 * Pictures, texts and music come from the user's Amiga floppy at runtime. */
#include "viper.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

int g_seq_amiga;

static uint8_t scr[200][320];
static uint16_t pal[32], pal_save_main[32], pal_save_stars[32];
static Image imA, imB, imC, imM;              /* 0x12BCC background, 0x12BD0 pieces, 0x12BD8, 0x12BD4 mask */
static uint8_t font[64][6];
static uint8_t *ix;                            /* IX2 flat data (texts) */
static long ixlen, ixbase;                     /* file offset of IX2 address 0x12C32 (the first text) */
static int state, finished, loaded, prog, result_code, answer_box;
static float tick_acc;
static unsigned rnd_seed;

typedef void (*Fn)(int);
static struct { int count; Fn fn; int param; } tm[32];

static void tm_clear(void) { for (int i = 0; i < 32; i++) tm[i].count = -1; }          /* 0x10982 */
static void sched_new(Fn fn, int delay, int param)                                       /* 0x10906 */
{
    for (int i = 0; i < 32; i++)
        if (tm[i].count < 0) { tm[i].fn = fn; tm[i].param = param; tm[i].count = delay; return; }
}
static void sched(Fn fn, int delay, int param)                                           /* 0x1092E */
{
    for (int i = 0; i < 32; i++)
        if (tm[i].fn == fn && tm[i].count >= 0) { tm[i].count = delay; tm[i].param = param; return; }
    sched_new(fn, delay, param);
}
static void tm_tick(void)                                                                /* 0x10958 */
{
    for (int i = 0; i < 32; i++)
        if (tm[i].count >= 0 && --tm[i].count < 0) tm[i].fn(tm[i].param);
}

static int rnd(int n)                                                                    /* 0x10D8C */
{
    unsigned v = rnd_seed * 2u;
    if (rnd_seed & 0x80000000u || v == 0) v ^= 0x13872EC5u;
    rnd_seed = v + 0x3B027E51u;
    return (int)((rnd_seed & 0xFFFF) % (unsigned)n);
}

/* ---- drawing ---- */
static void show(const Image *im) { if (im->px) memcpy(scr, im->px, sizeof scr); }        /* 0x1041A / 0x10446 */
static void blit(int sx, int sy, int dx, int dy, int w, int h)                            /* 0x10310, mask */
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int X = dx + x, Y = dy + y, xs = sx + x, ys = sy + y;
            if (X < 0 || Y < 0 || X >= 320 || Y >= 200 || xs < 0 || ys < 0 || xs >= 320 || ys >= 200) continue;
            if (imM.px && !(imM.px[ys * 320 + xs] & 1)) continue;
            scr[Y][X] = imB.px[ys * 320 + xs];
        }
}
static void put_char(int ch, int x, int y, int c)                                         /* 0x12648 */
{
    if (ch < 0x20 || ch > 0x5F) return;
    for (int r = 0; r < 6; r++)
        for (int k = 0; k < 8; k++)
            if (font[ch - 0x20][r] & (0x80 >> k) && x + k >= 0 && x + k < 320 && y + r < 200) scr[y + r][x + k] = (uint8_t)c;
}
static void put_text(const char *s, int x, int y, int c) { for (; *s; s++, x += 6) put_char((unsigned char)*s, x, y, c); }
static const char *ix_text(unsigned addr) { long o = ixbase + (long)(addr - 0x12C32); return o >= 0 && o < ixlen ? (const char *)ix + o : ""; }

/* fade of colours 4/5/6 (the green credits), level 0..0xF0 in steps of 0x10 */
static int fade_level;
static void fade_set(int lv)
{
    fade_level = lv;
    pal[4] = (uint16_t)((lv * 0x70 / 0xF0) & 0xF0);
    pal[5] = (uint16_t)lv;
    pal[6] = (uint16_t)((lv * 0xA0 / 0xF0) & 0xF0);
}

/* ---- typewriter 0x126D0 / 0x126EC: one character a tick at the bottom line (x 112, y 182), a new line
 * moves plane 4 of the window x 112-286, y 70-194 up by 7 rows (0x104CA) ---- */
static const char *tw;
static int tw_x, tw_done;
static void tw_scroll(void)
{
    for (int y = 70; y <= 187; y++)
        for (int x = 112; x <= 286; x++) scr[y][x] = (uint8_t)((scr[y][x] & 15) | (scr[y + 7][x] & 16));
    for (int y = 188; y <= 194; y++)
        for (int x = 112; x <= 286; x++) scr[y][x] &= 15;
}
static void tw_step(int p)
{
    (void)p;
    int ch = (unsigned char)*tw;
    if (ch == '|' || ch == 0) { tw_done = 1; return; }
    tw++;
    if (ch == '\n') { tw_scroll(); tw_x = 0x70; }
    else { put_char(ch, tw_x, 0xB6, 0x10); tw_x += 6; }
    sched(tw_step, 1, 0);
}
static void tw_start(unsigned addr) { tw = ix_text(addr); tw_x = 0x70; tw_done = 0; tw_step(0); }

/* ---- the scenes ---- */
static void c_11348(int); static void c_113aa(int); static void c_11418(int); static void c_1148c(int);
static void c_114ee(int); static void c_1155c(int); static void c_115d0(int); static void c_11604(int);
static void c_11648(int); static void c_11690(int); static void c_116f6(int); static void c_1170c(int);
static void c_11750(int); static void c_11766(int); static void c_117ac(int); static void c_117c2(int);
static void c_11806(int); static void c_1181c(int); static void c_1186a(int); static void c_11898(int);
static void c_118b0(int); static void c_119b2(int); static void c_11a8a(int); static void c_11abc(int);
static void c_11b20(int); static void c_11b4a(int); static void c_11ef0(int); static void c_11f20(int);
static void c_11f84(int); static void c_page_wait(int);

static void fade_in(Fn self, Fn next, int p)          /* 0x113AA: up to 0xF0, then 120 ticks */
{
    (void)p;
    if (fade_level == 0xF0) { sched_new(next, 0x78, 0); return; }
    fade_set(fade_level + 0x10);
    sched(self, 1, 0);
}
static void fade_out(Fn self, Fn next, int p)         /* 0x11418: down to 0x10, then stars, 30 ticks */
{
    (void)p;
    if (fade_level == 0x10) { show(&imA); sched_new(next, 0x1E, 0); return; }
    fade_set(fade_level - 0x10);
    sched(self, 1, 0);
}
static void c_11348(int p) { (void)p; fade_set(0); blit(9, 0x50, 0x4D, 0x51, 0xA7, 0x27); sched_new(c_113aa, 1, 0); }
static void c_113aa(int p) { fade_in(c_113aa, c_11418, p); }
static void c_11418(int p) { fade_out(c_11418, c_1148c, p); }
static void c_1148c(int p) { (void)p; fade_set(0); blit(7, 0x77, 0x5C, 0x46, 0x89, 0x3C); sched_new(c_114ee, 1, 0); }
static void c_114ee(int p) { fade_in(c_114ee, c_1155c, p); }
static void c_1155c(int p) { fade_out(c_1155c, c_115d0, p); }
static void c_115d0(int p)                            /* waits for the music's mark, then the title */
{
    (void)p;
    if (!snd_amiga_music_flag()) { sched(c_115d0, 2, 0); return; }
    memcpy(pal, pal_save_main, sizeof pal);             /* 0x11032 */
    show(&imC);
    sched_new(c_11604, 0xF, 0);
}
static void c_11604(int p) { (void)p; blit(0xC, 0, 0x6E, 0x7B, 0x64, 0xE); sched_new(c_11648, 0xF, 0); }
static void c_11648(int p) { (void)p; blit(0x75, 0, 0x68, 0x81, 0xB, 1); sched_new(c_11690, 5, 0x68); }
static void c_11690(int p)                            /* the line under ACCOLADE grows */
{
    int x = p + 5;
    if (x >= 0xCC) { sched_new(c_116f6, 0x37, 0); return; }
    blit(0x75, 0, x, 0x81, 0xB, 1);
    sched(c_11690, 0, x);
}
static void c_116f6(int p) { (void)p; show(&imC); sched_new(c_1170c, 0x1E, 0); }
static void c_1170c(int p) { (void)p; blit(0xD, 0x20, 0x3E, 0x75, 0xC3, 0x1D); sched_new(c_11750, 0x5A, 0); }
static void c_11750(int p) { (void)p; show(&imC); sched_new(c_11766, 0x1E, 0); }
static void c_11766(int p) { (void)p; blit(0x75, 0xB2, 0x3B, 0x77, 0xCB, 0x16); sched_new(c_117ac, 0x5A, 0); }
static void c_117ac(int p) { (void)p; show(&imC); sched_new(c_117c2, 0x1E, 0); }
static void c_117c2(int p) { (void)p; blit(1, 0x17, 0x28, 0x7E, 0xEF, 8); sched_new(c_11806, 0x5A, 0); }
static void c_11806(int p) { (void)p; show(&imC); sched_new(c_11604, 0x1E, 0); }

static void c_1181c(int p) { (void)p; state = 1; blit(1, 0xE, 0x28, 0xB9, 0xEF, 9); sched_new(c_1186a, 2, 0); }
static void c_1186a(int p)
{
    (void)p;
    if (!snd_amiga_music_flag()) { sched(c_1186a, 2, 0); return; }
    snd_amiga_music(40, -1, 447, 64);                   /* 0x124E6: piece 9 again and again */
    sched(c_11898, 0x1E, 0);
}
static void c_11898(int p) { (void)p; show(&imA); sched_new(c_118b0, 0x1E, 0); }
static void c_118b0(int d)                            /* the stars scroll up, new ones at the bottom */
{
    d++;
    if (d == 0xC7) {
        memcpy(imA.px, scr, sizeof scr);                /* 0x1063C: the screen becomes the background */
        free(imB.px); free(imM.px); imB.px = imM.px = NULL;
        amiga_picture("graphics/Ship.gfx", &imB, pal);  /* 0x10AA6, its palette */
        amiga_picture("graphics/ShipMask.gfx", &imM, NULL);
        sched_new(c_119b2, 0xF, 0);
        return;
    }
    memmove(scr[0], scr[1], 199 * 320);
    for (int w = 0; w < 20; w++) {
        int bits = 0;
        if (!rnd(0x32)) bits = 29; else if (!rnd(0x2D)) bits = 27; else if (!rnd(0x1E)) bits = 26;
        int k = bits ? rnd(16) : 0;
        for (int i = 0; i < 16; i++) scr[199][w * 16 + i] = (uint8_t)(bits && i == 15 - k ? bits : 0);
    }
    sched(c_118b0, 1, d);
}
static int ship_x = -132;
static void c_119b2(int p)                            /* the ship crosses from the top left */
{
    (void)p;
    show(&imA);
    ship_x += 2;
    int y = 0xF0 - (0x140 - ship_x) / 2;
    if (y >= 0xC7) { sched(c_11a8a, 0x1E, 0); return; }
    int sx, w, dx;
    if (ship_x < 0) { sx = -ship_x + 0xD; w = 0x90 - sx; dx = 0; }
    else { sx = 0xD; w = ship_x - 0xBC < 0 ? 0x83 : 0x83 - (ship_x - 0xBC); dx = ship_x; }
    int h = y - 0x82 < 0 ? 0x45 : 0x45 - (y - 0x82);
    blit(sx, 0, dx, y, w, h);
    sched(c_119b2, 0, 0);
}
static void c_11a8a(int p)                            /* the cockpit */
{
    (void)p;
    state = 2;
    Image *im[4] = { &imA, &imB, &imM, &imC };
    for (int i = 0; i < 4; i++) { free(im[i]->px); im[i]->px = NULL; }
    amiga_picture("graphics/Panel2.gfx", &imA, NULL);
    amiga_picture("graphics/Other.gfx", &imB, NULL);
    amiga_picture("graphics/OtherMask.gfx", &imM, NULL);
    amiga_picture("graphics/PanelUp.gfx", &imC, pal);   /* its palette for all of them */
    snd_amiga_music(42, -1, 447, 64);                   /* 0x1250C: piece 7 again and again */
    show(&imA);
    sched_new(c_11abc, 0x1E, 0);
}
static void blink(Fn self, Fn next, unsigned text, int x, int d)   /* 0x11ABC / 0x11F20 */
{
    int c = d & 1 ? 0xC : 0xB;
    d++;
    if (d == 8) { sched_new(next, 0x1E, 0); return; }
    put_text(ix_text(text), x, 0xB8, c);
    sched(self, 0x1E, d);
}
static void c_11abc(int d) { blink(c_11abc, c_11b20, 0x136E4, 0x55, d); }
static void c_11b20(int p) { (void)p; show(&imC); tw_start(0x12C32); sched(c_11b4a, 0xA, 0); }
static void c_11b4a(int p)
{
    (void)p;
    if (!tw_done) { sched(c_11b4a, 0xA, 0); return; }
    sched(c_11ef0, 0x1E, 0);                            /* (0x11B7A copy protection skipped) */
}
static void c_11ef0(int p) { (void)p; state = 5; show(&imA); sched_new(c_11f20, 0x1E, 0); }
static void c_11f20(int d) { blink(c_11f20, c_11f84, 0x136FE, 0x37, d); }

/* the maps (0x12038 / 0x1216A): 4 pictures every 3 ticks, after clearing x 16-111, y 78-160 */
static const int map_frames[2][4][6] = {
    { { 267, 90, 59, 109, 5, 5 }, { 296, 118, 50, 99, 24, 27 }, { 220, 80, 44, 91, 36, 42 }, { 253, 0, 37, 83, 51, 78 } },
    { { 266, 80, 63, 112, 6, 7 }, { 286, 79, 50, 102, 34, 28 }, { 155, 80, 41, 96, 53, 40 }, { 148, 0, 18, 78, 92, 79 } } };
static int map_which;
static void map_clear(void) { for (int y = 78; y <= 160; y++) memset(&scr[y][16], 0, 96); }   /* 0x1224A */
static void map_step(int d)
{
    int f;
    if (d < 0) { d++; if (d == 0) { map_clear(); return; } sched(map_step, 3, d); f = -d - 1; }
    else { d++; if (d != 4) sched(map_step, 3, d); f = d - 1; }
    map_clear();
    const int *m = map_frames[map_which][f];
    blit(m[0], m[1], m[2], m[3], m[4], m[5]);
}
static void map_start(int which, int d) { map_which = which; map_step(d); }

static const unsigned pages[5] = { 0x12E4D, 0x12F42, 0x1318A, 0x132F8, 0x13522 };
static const int page_map[5][2] = { { -1, 0 }, { 0, 0 }, { 0, -4 }, { 1, 0 }, { 1, -4 } };
static int page_i;
static void c_end(int p) { (void)p; finished = 1; }                   /* 0x12242 */
static void page_start(int i)
{
    page_i = i;
    tw_start(pages[i]);
    if (page_map[i][0] >= 0) map_start(page_map[i][0], page_map[i][1]);
    sched(c_page_wait, 0xA, 0);
}
static void c_page_wait(int p)                        /* 0x11FAE, 0x12008, 0x120E0, 0x1213A, 0x12212 */
{
    (void)p;
    if (!tw_done) { sched(c_page_wait, 0xA, 0); return; }
    if (page_i == 4) { sched(c_end, 0x5A, 0); return; }
    page_start(page_i + 1);
}
static void c_11f84(int p) { (void)p; show(&imC); page_start(0); }

/* ---- the endings ---- */
static const char *find_text(const char *what)
{
    long n = (long)strlen(what);
    for (long i = 0; i + n <= ixlen; i++) if (!memcmp(ix + i, what, n)) return (const char *)ix + i;
    return "";
}
static const char *after_bar(const char *t) { const char *b = strchr(t, '|'); return b ? b + 1 : ""; }
static const char *tw_page;
static void tw_start_text(const char *t) { tw = t; tw_x = 0x70; tw_done = 0; tw_step(0); }

/* EX2 */
static int ex_kind;
static void e_10ffc(int); static void e_11028(int); static void e_1108c(int); static void e_110c6(int); static void e_110f6(int);
static void e_10ffc(int p) { (void)p; show(&imA); sched_new(e_11028, 0x1E, 0); }
static void e_11028(int d) { int c = d & 1 ? 0xC : 0xB; d++; if (d == 8) { sched_new(e_1108c, 0x1E, 0); return; }
                             put_text(find_text("INCOMING MESSAGE FOR SLS DEFIANCE"), 0x37, 0xB8, c); sched(e_11028, 0x1E, d); }
static void e_1108c(int p)
{
    (void)p;
    show(&imC);
    const char *a = find_text("MESSAGE FROM HIGH COMMAND...");
    tw_start_text(ex_kind == 1 ? a : after_bar(a));      /* 0x11C0E: 0 failure, else Gar destroyed */
    sched(e_110c6, 0xA, 0);
}
static void e_110c6(int p) { (void)p; if (tw_done) sched(e_110f6, 0x1E, 0); else sched(e_110c6, 0xA, 0); }
static void e_110f6(int p)                            /* "PLAY AGAIN ?" with the YES and NO boxes of Word */
{
    (void)p;
    show(&imC);
    put_text("PLAY AGAIN ?", 0x7C, 0x64, 0x1F);
    blit(8, 0xB4, 0x62, 0x73, 0x28, 0x14);
    blit(0x38, 0xB4, 0xB7, 0x73, 0x28, 0x14);
    state = 7;                                          /* waiting for YES / NO */
}

/* WX2 */
static Image imS;                                     /* Stars, loaded after the second page (0x10B98) */
static uint16_t pal_end[32];
static void w_112ac(int); static void w_112d8(int); static void w_1133c(int); static void w_11366(int); static void w_11396(int);
static void w_113f4(int); static void w_1142a(int); static void w_11480(int); static void w_1149c(int); static void w_11526(int);
static void w_1154a(int); static void w_wait_flag(int);
static void w_112ac(int p) { (void)p; show(&imA); sched_new(w_112d8, 0x1E, 0); }
static void w_112d8(int d) { int c = d & 1 ? 0xC : 0xB; d++; if (d == 8) { sched_new(w_1133c, 0x1E, 0); return; }
                             put_text(find_text("INCOMING MESSAGE FOR SLS DEFIANCE"), 0x37, 0xB8, c); sched(w_112d8, 0x1E, d); }
static void w_1133c(int p) { (void)p; show(&imC); tw_page = find_text("MESSAGE FROM HIGH COMMAND..."); tw_start_text(tw_page); sched(w_11366, 0xA, 0); }
static void w_11366(int p) { (void)p; if (tw_done) sched(w_11396, 0, 0); else sched(w_11366, 0xA, 0); }
static void w_11396(int p)                            /* the medal, then the second page */
{
    (void)p;
    blit(0x53, 0x71, 0x24, 0x5B, 0x2D, 0x39);
    tw_start_text(after_bar(tw_page));
    sched(w_113f4, 0xA, 0);
}
static void w_113f4(int p)
{
    (void)p;
    if (!tw_done) { sched(w_113f4, 0xA, 0); return; }
    amiga_picture("graphics/Stars.gfx", &imS, NULL);     /* 0x10B98 */
    sched(w_1142a, 0x78, 0);
}
static void w_1142a(int p)                            /* stars, the big ship */
{
    (void)p;
    snd_amiga_music(28, -1, 447, 10);                   /* 0x11712: piece 9, quiet */
    memcpy(pal, pal_end, sizeof pal);                   /* 0x10FBC: TheEnd's palette */
    show(&imS);
    blit(7, 0, 0x5B, 0x51, 0x89, 0x26);
    sched_new(w_11480, 0x1E, 0);
}
static void w_11480(int p)
{
    (void)p;
    snd_amiga_music(32, 32, 1588, 64);                  /* 0x11738: piece 8 low, marked */
    sched(w_wait_flag, 1, 0);
}
static void w_wait_flag(int p)
{
    (void)p;
    if (!snd_amiga_music_flag()) { sched(w_wait_flag, 1, 0); return; }
    snd_amiga_music(0, -1, 447, 64);                    /* 0x116EC: the tune */
    w_1149c(0);
}
static const int ship_frames[6][6] = { { 11, 95, 141, 92, 37, 19 }, { 5, 38, 114, 88, 91, 25 }, { 5, 65, 137, 95, 43, 12 },
                                       { 11, 78, 149, 99, 21, 5 }, { 9, 85, 156, 101, 7, 2 }, { 15, 89, 159, 101, 1, 1 } };
static void w_1149c(int d)                            /* the ship flies away and gets smaller */
{
    int f = d;
    if (d == 5) { sched(w_11526, 2, 0); show(&imS); }
    else if (d == 0) sched(w_1149c, 0xA, 1);
    else { sched(w_1149c, 2, d + 1); show(&imS); }
    const int *m = ship_frames[f];
    blit(m[0], m[1], m[2], m[3], m[4], m[5]);
}
static void w_11526(int p) { (void)p; show(&imS); sched(w_1154a, 0xA, 0); }
static int end_wait;
static void w_end(int p) { (void)p; result_code = 1; finished = 1; }
static void w_1154a(int p) { (void)p; state = 8; blit(0x98, 0, 0x64, 0x33, 0x78, 0x61); end_wait = 1; sched(w_end, 300, 0); }

static int load_music(const char *prog_name, const char *snd)
{
    long sl, pl;
    uint8_t *sm = amiga_file(snd, &sl), *pr = amiga_file(prog_name, &pl);
    int ok = 0;
    if (sm && pr) {
        if (!strcmp(snd, "sound/End.snd")) {             /* EX2: one piece, again and again */
            uint32_t seg[2] = { 0, (uint32_t)sl }; int16_t seq[2] = { 0, -2 };
            snd_amiga_music_set((const int8_t *)sm, sl, seg, 1, seq, 2); ok = 1;
        } else
            for (long p = 0; p + 44 + 120 <= pl && !ok; p += 2) {     /* 11 piece offsets, the sequence after */
                uint32_t seg[11]; int16_t seq[60]; int good = 1;
                for (int i = 0; i < 11; i++) {
                    seg[i] = (uint32_t)pr[p + 4 * i] << 24 | pr[p + 4 * i + 1] << 16 | pr[p + 4 * i + 2] << 8 | pr[p + 4 * i + 3];
                    if ((i == 0 && seg[0]) || (i && seg[i] <= seg[i - 1])) { good = 0; break; }
                }
                if (!good || seg[10] != (uint32_t)sl) continue;
                for (int i = 0; i < 60; i++) seq[i] = (int16_t)(pr[p + 44 + 2 * i] << 8 | pr[p + 45 + 2 * i]);
                snd_amiga_music_set((const int8_t *)sm, sl, seg, 10, seq, 60); ok = 1;
            }
    }
    free(sm); free(pr);
    return ok;
}

/* ---- interface for seq.c ---- */
static void unload(void)
{
    Image *im[5] = { &imA, &imB, &imM, &imC, &imS };
    for (int i = 0; i < 5; i++) { free(im[i]->px); im[i]->px = NULL; }
    free(ix); ix = NULL;
}

static void font_from(const Image *im, int y0, int y1)   /* 0x125F8 / EX2 0x113C8 / WX2 0x11884 */
{
    for (int ch = 0; ch < 64; ch++)
        for (int r = 0; r < 6; r++) {
            int y = (ch < 32 ? y0 : y1) + r, x0 = (ch & 31) * 8, b = 0;
            for (int k = 0; k < 8; k++) if (im->px[y * 320 + x0 + k] & 1) b |= 0x80 >> k;
            font[ch][r] = (uint8_t)b;
        }
}

int amiga_seq_start(int kind)
{
    unload();
    loaded = 0;
    prog = kind == 0 ? 0 : kind == 3 ? 2 : 1;
    static const char *names[3] = { "IX2", "EX2", "WX2" };
    ix = amiga_file(names[prog], &ixlen);
    if (!ix) return 0;
    rnd_seed = (unsigned)time(NULL) | 1;
    tm_clear();
    state = 0; finished = 0; tick_acc = 0; ship_x = -132; result_code = 0; answer_box = -1; end_wait = 0;
    uint16_t tmp[32];
    if (prog == 0) {
        ixbase = -1;
        static const char key[] = "THE FOLLOWING SYSTEMS HAVE";
        for (long i = 0; i + (long)sizeof key < ixlen; i++)
            if (!memcmp(ix + i, key, sizeof key - 1)) { ixbase = i; break; }
        /* 0x109A4: Word + mask, Main (its palette kept), Stars (its palette kept and set); the font = Word
         * rows 64-69 / 72-77, plane 0, 8 pixels a character (0x125F8) */
        int ok = ixbase >= 0 && amiga_picture("graphics/Word.gfx", &imB, tmp) && amiga_picture("graphics/WordMask.gfx", &imM, NULL) &&
                 amiga_picture("graphics/Main.gfx", &imC, pal_save_main) && amiga_picture("graphics/Stars.gfx", &imA, pal_save_stars) &&
                 load_music("IX2", "sound/IE.snd");
        if (!ok) { unload(); return 0; }
        font_from(&imB, 64, 72);
        memcpy(pal, pal_save_stars, sizeof pal);
        show(&imA);
        snd_amiga_music(0, 0xD, 447, 64);               /* 0x12488(0), mark at entry 13 */
        sched_new(c_11348, 0x3C, 0);
    } else if (prog == 1) {
        /* EX2: Word + mask, Panel2, PanelUp (its palette); End.snd again and again */
        ex_kind = kind;
        int ok = amiga_picture("graphics/Word.gfx", &imB, tmp) && amiga_picture("graphics/WordMask.gfx", &imM, NULL) &&
                 amiga_picture("graphics/Panel2.gfx", &imA, NULL) && amiga_picture("graphics/PanelUp.gfx", &imC, pal) &&
                 load_music("EX2", "sound/End.snd");
        if (!ok) { unload(); return 0; }
        font_from(&imB, 64, 72);
        snd_amiga_music(0, -1, 447, 64);
        e_10ffc(0);
    } else {
        /* WX2: Panel2, TheEnd (palette kept), TheEndMask, PanelUp (its palette); font = TheEnd rows 185 / 193;
         * at first piece 7 quietly at period 1192 (0x11762) */
        int ok = amiga_picture("graphics/Panel2.gfx", &imA, NULL) && amiga_picture("graphics/TheEnd.gfx", &imB, pal_end) &&
                 amiga_picture("graphics/TheEndMask.gfx", &imM, NULL) && amiga_picture("graphics/PanelUp.gfx", &imC, pal) &&
                 load_music("WX2", "sound/IE.snd");
        if (!ok) { unload(); return 0; }
        font_from(&imB, 185, 193);
        snd_amiga_music(30, -1, 1192, 10);
        w_112ac(0);
    }
    loaded = 1;
    return 1;
}

int amiga_seq_update(float dt, int skip, int skip_all, int *result)
{
    if (!loaded) { *result = 0; return 0; }
    if (skip_all && prog == 0) finished = 1;
    if (answer_box >= 0 && state == 7) { result_code = answer_box ? 1 : 2; finished = 1; }   /* PLAY AGAIN ? */
    if (skip && state == 8) { result_code = 1; finished = 1; }                               /* after THE END */
    if (skip_all && prog != 0) {                        /* skipped: straight to the question / new game */
        if (prog == 1 && state != 7) { tm_clear(); finished = 0; e_110f6(0); skip_all = 0; }
        else if (prog == 2) result_code = 1;
    }
    if (skip && prog == 0) {                            /* a click (0x10CBC) */
        if (state == 0) {
            snd_amiga_music(0x26, 0, 447, 64);          /* the closing phrase, mark at entry 0 */
            tm_clear();
            memcpy(pal, pal_save_stars, sizeof pal);    /* 0x11058 */
            show(&imA);
            sched_new(c_1181c, 0xA, 0);
        } else if (state == 1) { tm_clear(); show(&imA); c_11a8a(0); }
        else if (state == 2) { tm_clear(); c_11ef0(0); }          /* the copy protection is skipped */
    }
    tick_acc += dt * 50.0f;
    int n = 0;
    while (tick_acc >= 1.0f && n++ < 10 && !finished) { tick_acc -= 1.0f; tm_tick(); }
    if (finished) { snd_amiga_music(-1, -1, 0, 0); unload(); loaded = 0; *result = result_code; return 0; }
    return 1;
}

void amiga_seq_draw(uint32_t *fb)
{
    uint32_t rgb[32];
    for (int i = 0; i < 32; i++) {
        uint16_t c = pal[i];
        rgb[i] = (uint32_t)(((c >> 8) & 15) * 17) << 16 | (((c >> 4) & 15) * 17) << 8 | (c & 15) * 17;
    }
    for (int y = 0; y < ORIG_H; y++)
        for (int x = 0; x < ORIG_W; x++) {
            uint32_t c = rgb[scr[y][x] & 31];
            uint32_t *row = fb + (y * UI_SCALE) * SCR_W + x * UI_SCALE;
            for (int j = 0; j < UI_SCALE; j++, row += SCR_W)
                for (int i = 0; i < UI_SCALE; i++) row[i] = c;
        }
}

/* PLAY AGAIN ?: YES (98,115) / NO (183,115), 40x20 (EX2) */
void amiga_seq_click(int x, int y)
{
    if (!loaded || state != 7 || y < 0x73 || y >= 0x73 + 0x14) return;
    if (x >= 0x62 && x < 0x62 + 0x28) answer_box = 1;
    if (x >= 0xB7 && x < 0xB7 + 0x28) answer_box = 0;
}
void amiga_seq_answer(int yes) { if (loaded && state == 7) answer_box = yes ? 1 : 0; }
