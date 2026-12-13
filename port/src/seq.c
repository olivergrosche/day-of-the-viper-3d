/* Day of the Viper – intro and end sequences, rebuilt from the original (REVERSE.md › Sequences):
 *   intro 0x105CA: ACCO.SDW (0x10D8E), wipe, TITLE.SDW, PANDW + "SYSTEM FAILURE", PANUP + typed text
 *         table DS:0x1E10 (damage report), [copy protection 0x10A00 skipped], PANUP + DS:0x1E64 (briefing)
 *   end 0x10736(state): PANDW + "MESSAGE FOR SLS DEFIANCE", PANUP + DS:0x1F1A / 0x1F3A / 0x1F5A,
 *         state 3: THE_END1 ship flying off (0x11126) and THE_END2 "THE END" (0x112CC),
 *         states 1/2: "DO YOU WANT TO START A NEW GAME?" (0x1085A)
 * Typing like 0x01374/0x0179E: the bottom line (x 70, baseline 185) is typed, older lines move up 7 px. */
#include "viper.h"
#include <stdio.h>
#include <string.h>

enum { S_PIC, S_WAIT, S_WIPE, S_TEXTAT, S_TYPE, S_END1, S_END2, S_ASKNEW, S_DONE, S_DISSOLVE, S_BLACK };
typedef struct { int op; int a, b, c, d; const char *s; } Step;

static Image pics[6];                  /* ACCO, TITLE, PANDW, PANUP, THE_END1, THE_END2 */
enum { P_ACCO, P_TITLE, P_PANDW, P_PANUP, P_END1, P_END2 };
static int loaded;

static Step steps[24];
static int nsteps, cur;
static float t;
static uint8_t scr[ORIG_H][ORIG_W];
/* typing state */
static long tbl;
static int line_i, char_i, typed_done;
static char hist[16][33];
static int nhist;
static int answer;                     /* new game prompt: 1 yes, 0 no, -1 pending */
static unsigned lfsr, lfsr_n;          /* dissolve 0x12B23 */

static uint8_t byte_at(long lin) { return (uint8_t)(exe_u16(lin) & 0xFF); }

static void fill(int x0, int y0, int x1, int y1, int c)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (x >= 0 && y >= 0 && x < ORIG_W && y < ORIG_H) scr[y][x] = (uint8_t)c;
}

static void glyph(int x, int y, int ch, int c)
{
    if (ch < '!' || ch > 'Z') return;
    long g = EXE_DS + 0x4EC0 + (ch - '!') * 5;
    for (int r = 0; r < 5; r++) {
        uint8_t b = byte_at(g + r);
        for (int k = 0; k < 5; k++)
            if (b & (0x80 >> k) && y - r >= 0 && y - r < ORIG_H && x + k < ORIG_W) scr[y - r][x + k] = (uint8_t)c;
    }
}

/* f_016B6: clear (x, y-4)-(x+6n-1, y+1) with bg, then the text (n = 32 columns) */
static void text_at(int x, int y, const char *s, int fg, int bg, int cols, int nch)
{
    fill(x, y - 4, x + cols * 6 - 1, y + 1, bg);
    for (int i = 0; s[i] && i < nch && i < cols; i++) glyph(x + i * 6, y, (unsigned char)s[i], fg);
}

static void show_pic(int p)
{
    const Image *im = &pics[p];
    for (int y = 0; y < ORIG_H; y++)
        for (int x = 0; x < ORIG_W; x++) {
            uint8_t c = (im->px && x < im->w && y < im->h) ? im->px[y * im->w + x] : 0;
            scr[y][x] = c == 255 ? 0 : c;
        }
}

static void frame_rect(int x0, int y0, int x1, int y1, int c)
{
    fill(x0, y0, x1, y0, c); fill(x0, y1, x1, y1, c); fill(x0, y0, x0, y1, c); fill(x1, y0, x1, y1, c);
}

/* copy a rectangle of an end picture to the screen (f_14DEA with the frame tables 1775:04F2/052A) */
static void blit(int p, int x0, int y0, int x1, int y1, int dx, int dy)
{
    const Image *im = &pics[p];
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int X = dx + x - x0, Y = dy + y - y0;
            if (X < 0 || Y < 0 || X >= ORIG_W || Y >= ORIG_H || !im->px || x >= im->w || y >= im->h) continue;
            uint8_t c = im->px[y * im->w + x];
            scr[Y][X] = c == 255 ? 0 : c;
        }
}

static void end_frame(int p, int i)
{
    long s = EXE_FAR + 0x04F2 + i * 8, d = EXE_FAR + 0x052A + i * 8;
    fill(0, 0, ORIG_W - 1, ORIG_H - 1, 0);
    blit(p, exe_u16(s), exe_u16(s + 2), exe_u16(s + 4), exe_u16(s + 6), exe_u16(d), exe_u16(d + 2));
}

int seq_init(const char *datadir)
{
    static const char *names[6] = { "ACCO", "TITLE", "PANDW", "PANUP", "THE_END1", "THE_END2" };
    char p[640];
    loaded = 1;
    for (int i = 0; i < 6; i++) {
        snprintf(p, sizeof p, "%s/PICS/%s.SDW", datadir, names[i]);
        if (!img_load_sdw(&pics[i], p)) { fprintf(stderr, "cannot load %s\n", p); loaded = 0; }
    }
    return loaded;
}

static void add(int op, int a, int b, int c, int d, const char *s)
{
    if (nsteps < 24) steps[nsteps++] = (Step){ op, a, b, c, d, s };
}

static void start_step(void)
{
    t = 0;
    Step *st = &steps[cur];
    switch (st->op) {
    case S_PIC: show_pic(st->a); break;
    case S_BLACK: fill(0, 0, ORIG_W - 1, ORIG_H - 1, 0); break;
    case S_DISSOLVE: lfsr = 0x3CBF; lfsr_n = 0; break;
    case S_TEXTAT: text_at(st->a, st->b, st->s, st->c, st->d, 32, 99); break;
    case S_TYPE:
        tbl = EXE_DS + st->a; line_i = 0; char_i = 0; typed_done = 0; nhist = 0;
        break;
    case S_ASKNEW:
        show_pic(P_PANUP);
        text_at(0x3F, 0x5F, exe_str(EXE_DS + 0x7CAF), 0xB, 0, 32, 99);     /* DO YOU WANT TO START A NEW GAME? */
        {
            long r = EXE_FAR + 0x0562;
            fill(exe_u16(r), exe_u16(r + 2), exe_u16(r + 4), exe_u16(r + 6), 0);
            text_at(0x82, 0x73, exe_str(EXE_DS + 0x7CD0), 7, 0, 3, 3);          /* YES */
            frame_rect(exe_u16(r), exe_u16(r + 2), exe_u16(r + 4), exe_u16(r + 6), 7);
            text_at(0xA6, 0x73, exe_str(EXE_DS + 0x7CD4), 0xD, 0, 2, 2);        /* NO */
            frame_rect(exe_u16(r + 8), exe_u16(r + 10), exe_u16(r + 12), exe_u16(r + 14), 0xD);
        }
        answer = -1;
        break;
    default: break;
    }
}

static int ami_active;                 /* the Amiga version's sequence runs instead (seq_amiga.c) */

void seq_start(int kind)                /* 0 intro, 1..3 end states */
{
    ami_active = g_seq_amiga && amiga_seq_start(kind);
    printf("[viper] %s %s\n", kind ? "ending" : "intro", ami_active ? "(Amiga)" : "(DOS)");
    nsteps = 0; cur = 0;
    if (kind == 0) {
        /* 0x10D8E: ACCO dissolves in, wait 25, the magenta streak, wait 50, TITLE dissolves in */
        add(S_BLACK, 0, 0, 0, 0, NULL);
        add(S_DISSOLVE, P_ACCO, 1600, 0, 0, NULL); add(S_WAIT, 1200, 0, 0, 0, NULL);
        add(S_WIPE, 0, 0, 0, 0, NULL);      add(S_WAIT, 2400, 0, 0, 0, NULL);
        add(S_DISSOLVE, P_TITLE, 1600, 0, 0, NULL); add(S_WAIT, 6000, 0, 0, 0, NULL);
        add(S_PIC, P_PANDW, 0, 0, 0, NULL);
        add(S_TEXTAT, 0x71, 0xBC, 0xD, 0, exe_str(EXE_DS + 0x7BC6));        /* SYSTEM FAILURE */
        add(S_WAIT, 3000, 0, 0, 0, NULL);
        add(S_PIC, P_PANUP, 0, 0, 0, NULL); add(S_TYPE, 0x1E10, 0, 0, 0, NULL);
        add(S_PIC, P_PANDW, 0, 0, 0, NULL); add(S_WAIT, 2500, 0, 0, 0, NULL);
        add(S_PIC, P_PANUP, 0, 0, 0, NULL); add(S_TYPE, 0x1E64, 0, 0, 0, NULL);
        add(S_PIC, P_PANDW, 0, 0, 0, NULL); add(S_WAIT, 2500, 0, 0, 0, NULL);
    } else {
        static const int texts[4] = { 0, 0x1F1A, 0x1F3A, 0x1F5A };
        add(S_PIC, P_PANDW, 0, 0, 0, NULL);
        add(S_TEXTAT, 0x5A, 0xBC, 0xD, 0, exe_str(EXE_DS + 0x7C96));        /* MESSAGE FOR SLS DEFIANCE */
        add(S_WAIT, 3000, 0, 0, 0, NULL);
        add(S_PIC, P_PANUP, 0, 0, 0, NULL); add(S_TYPE, texts[kind], 0, 0, 0, NULL);
        add(S_PIC, P_PANDW, 0, 0, 0, NULL); add(S_WAIT, 1500, 0, 0, 0, NULL);
        if (kind == 3) {
            add(S_END1, 0, 0, 0, 0, NULL); add(S_END2, 0, 0, 0, 0, NULL); add(S_WAIT, 6000, 0, 0, 0, NULL);
        } else add(S_ASKNEW, 0, 0, 0, 0, NULL);
    }
    add(S_DONE, 0, 0, 0, 0, NULL);
    start_step();
}

static void next_step(void)
{
    if (cur < nsteps - 1) { cur++; start_step(); }
}

/* the typed text: returns 1 when finished */
static int type_update(void)
{
    const char *line = exe_str(EXE_DS + exe_u16(tbl + 2 * line_i));
    if (!strcmp(line, "END") || line_i >= 120) return 1;
    int len = (int)strlen(line);
    int want = (int)(t / 0.03f);                          /* about 33 characters per second */
    char_i = want;
    text_at(0x46, 0xB9, line, 0xA, 0, 32, char_i);
    if (char_i >= len) {                                  /* line done: history moves up 7 px */
        if (nhist < 16) nhist++;
        for (int k = nhist - 1; k > 0; k--) memcpy(hist[k], hist[k - 1], sizeof hist[k]);
        snprintf(hist[0], sizeof hist[0], "%s", line);
        for (int k = 0; k < nhist && k < 15; k++) text_at(0x46, 0xB9 - 7 * (k + 1), hist[k], 0xA, 0, 32, 99);
        text_at(0x46, 0xB9, "", 0xA, 0, 32, 0);
        line_i++;
        t = 0;
    }
    return 0;
}

/* returns 1 while the sequence runs; *result: 0 go on to the game, 1 new game, 2 quit */
int seq_update(float dt, int skip, int skip_all, int *result)
{
    if (ami_active) return amiga_seq_update(dt, skip, skip_all, result);
    if (!loaded || cur >= nsteps) { *result = 0; return 0; }
    Step *st = &steps[cur];
    t += dt;
    if (skip_all && st->op != S_ASKNEW) {
        int ask = -1;
        for (int i = cur; i < nsteps; i++) if (steps[i].op == S_ASKNEW) ask = i;
        if (ask >= 0) { cur = ask; start_step(); return 1; }       /* an ending: go to the question */
        *result = steps[0].op == S_BLACK ? 0 : 1;
        cur = nsteps;
        return 0;
    }
    switch (st->op) {
    case S_PIC: case S_TEXTAT: next_step(); break;
    case S_WAIT: if (skip || t * 1000 >= st->a) next_step(); break;
    case S_BLACK: next_step(); break;
    case S_DISSOLVE: {                     /* 0x12A98 -> 0x12B23: the picture appears in 8-pixel groups in the
                                            * order of a 15-bit shift register (start 0x3CBF, 32767 steps;
                                            * values up to 8000 copy byte value-1 of the 40x200-byte page) */
        unsigned want = skip ? 32767 : (unsigned)(t * 1000 / st->b * 32767);
        if (want > 32767) want = 32767;
        const Image *im = &pics[st->a];
        while (lfsr_n < want) {
            unsigned a = lfsr ^ (lfsr >> 7);
            lfsr = (((a & 0xFF) << 8) ^ a) & 0x7FFF;
            lfsr_n++;
            if (lfsr == 0 || lfsr > 8000) continue;
            int byte = (int)lfsr - 1, y = byte / 40, x0 = (byte % 40) * 8;
            for (int x = x0; x < x0 + 8; x++) {
                uint8_t c = (im->px && x < im->w && y < im->h) ? im->px[y * im->w + x] : 0;
                scr[y][x] = c == 255 ? 0 : c;
            }
        }
        if (lfsr_n >= 32767) { show_pic(st->a); next_step(); }
        break;
    }
    case S_WIPE: {                         /* 0x10E08: a magenta 16-px block runs along y 62-65, black behind */
        int k = skip ? 18 : (int)(t / 0.02f);
        if (k > 18) k = 18;
        for (int i = 0; i < k; i++) {
            fill(i * 16, 0x3E, i * 16 + 15, 0x41, 0);
            fill(i * 16 + 16, 0x3E, i * 16 + 31, 0x41, 0xD);
        }
        if (k >= 18) next_step();
        break;
    }
    case S_TYPE:
        if (skip) { next_step(); break; }
        if (!typed_done && type_update()) { typed_done = 1; t = 0; }
        if (typed_done && t > 5.5f) next_step();           /* f_01DE0(100) after the last line */
        break;
    case S_END1: {                                         /* ship (frame 5) shrinks away: 5, 4..0 */
        int f = 5 - (int)(t / 0.25f);
        if (f < 0 || skip) { next_step(); break; }
        end_frame(P_END1, f);
        if (f == 5 && t > 1.0f && t < 1.2f) blit(P_END1, 0, 15, 79, 55, 120, 94);   /* engine flare */
        break;
    }
    case S_END2: {                                         /* THE END grows: 0..5 */
        int f = (int)(t / 0.2f);
        if (f > 5 || skip) { end_frame(P_END2, 5); next_step(); break; }
        end_frame(P_END2, f);
        break;
    }
    case S_ASKNEW:
        if (answer >= 0) { *result = answer ? 1 : 2; cur = nsteps; return 0; }
        break;
    case S_DONE:
        *result = steps[0].op == S_BLACK ? 0 : 1;   /* intro: the game; after a win: new game */
        cur = nsteps;
        return 0;
    }
    return 1;
}

/* mouse click / keys in the new game prompt (rects 1775:0562: YES, NO) */
void seq_click(int x, int y)
{
    if (ami_active) { amiga_seq_click(x, y); return; }
    if (cur >= nsteps || steps[cur].op != S_ASKNEW) return;
    long r = EXE_FAR + 0x0562;
    if (x >= exe_u16(r) && x <= exe_u16(r + 4) && y >= exe_u16(r + 2) && y <= exe_u16(r + 6)) answer = 1;
    if (x >= exe_u16(r + 8) && x <= exe_u16(r + 12) && y >= exe_u16(r + 10) && y <= exe_u16(r + 14)) answer = 0;
}

void seq_answer(int yes) { if (ami_active) { amiga_seq_answer(yes); return; } if (cur < nsteps && steps[cur].op == S_ASKNEW) answer = yes; }

void seq_draw(uint32_t *fb)
{
    if (ami_active) { amiga_seq_draw(fb); return; }
    for (int y = 0; y < ORIG_H; y++)
        for (int x = 0; x < ORIG_W; x++) {
            uint32_t c = ega_rgb[scr[y][x] & 63];
            uint32_t *row = fb + (y * UI_SCALE) * SCR_W + x * UI_SCALE;
            for (int j = 0; j < UI_SCALE; j++, row += SCR_W)
                for (int i = 0; i < UI_SCALE; i++) row[i] = c;
        }
}
