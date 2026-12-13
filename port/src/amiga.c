/* amiga.c – the Amiga version's graphics as an optional style (F9: DOS <-> Amiga).
 * Read straight from the user's Amiga floppy image (*.adf in the data folder, OFS): graphics/ *.gfx =
 * 32 palette words (0x0RGB) + one 'VDAT' chunk per bitplane (vertical word RLE of Deluxe Paint ST).
 * Amiga pixels are stored as 16 + index in the shared colour table ega_rgb[48]; in the Amiga style the
 * 16 DOS colours (all drawing that still comes from the DOS data) are shown as their nearest Amiga colour.
 * Nothing of the game is stored in the port. */
#include "viper.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *adf;
static long adf_len;
static uint16_t ami_pal[32];
static uint32_t dos_rgb[16];

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* find "dir/name" in the OFS root (names case-insensitive): returns the file header block or -1 */
static long adf_find(const char *path)
{
    long blk = 880;
    char part[64];
    while (*path) {
        const char *sl = strchr(path, '/');
        size_t n = sl ? (size_t)(sl - path) : strlen(path);
        if (n >= sizeof part) return -1;
        memcpy(part, path, n); part[n] = 0;
        path += n + (sl ? 1 : 0);
        const uint8_t *b = adf + blk * 512;
        long found = -1;
        for (int i = 0; i < 72 && found < 0; i++) {
            uint32_t k = be32(b + 24 + 4 * i);
            while (k && found < 0 && (long)k * 512 + 512 <= adf_len) {
                const uint8_t *h = adf + k * 512;
                int len = h[432];
                if (len == (int)strlen(part)) {
                    int eq = 1;
                    for (int c = 0; c < len; c++) eq &= toupper(h[433 + c]) == toupper((unsigned char)part[c]);
                    if (eq) found = (long)k;
                }
                k = be32(h + 496);
            }
        }
        if (found < 0) return -1;
        blk = found;
    }
    return blk;
}

static uint8_t *adf_read(const char *path, long *len)
{
    long hb = adf ? adf_find(path) : -1;
    if (hb < 0) return NULL;
    const uint8_t *h = adf + hb * 512;
    long size = (long)be32(h + 324), got = 0;
    uint8_t *out = malloc(size ? size : 1);
    if (!out) return NULL;
    const uint8_t *b = h;
    for (;;) {
        for (int i = 71; i >= 0 && got < size; i--) {             /* data block table, stored last to first */
            uint32_t d = be32(b + 24 + 4 * i);
            if (!d || (long)d * 512 + 512 > adf_len) continue;
            const uint8_t *db = adf + d * 512;
            long n = (long)be32(db + 12);                           /* OFS: 24-byte header, data size at +12 */
            if (n > 488) n = 488;
            if (got + n > size) n = size - got;
            memcpy(out + got, db + 24, n);
            got += n;
        }
        uint32_t ext = be32(b + 504);
        if (!ext || got >= size || (long)ext * 512 + 512 > adf_len) break;
        b = adf + ext * 512;
    }
    *len = got;
    return out;
}

/* VDAT bitplanes -> 320x200 image, pixel = 16 + colour index; pal receives the file's 32 colours */
static int gfx_decode(const uint8_t *d, long len, Image *img, uint16_t *pal)
{
    const int W = 320, H = 200, COLS = W / 16;
    if (len < 72) return 0;
    if (pal) for (int i = 0; i < 32; i++) pal[i] = be16(d + 2 * i);
    img->w = W; img->h = H;
    img->px = calloc((size_t)W * H, 1);
    if (!img->px) return 0;
    long p = 64;
    int plane = 0;
    uint16_t *col = malloc(sizeof(uint16_t) * COLS * H);
    while (p + 8 <= len && !memcmp(d + p, "VDAT", 4) && plane < 5) {
        long n = (long)be32(d + p + 4);
        const uint8_t *ch = d + p + 8;
        if (p + 8 + n > len) break;
        int cnt = be16(ch);
        const uint8_t *cmd = ch + 2;
        int ncmd = cnt - 2;
        const uint8_t *wd = ch + cnt;
        long nw = (n - cnt) / 2, wi = 0, out = 0, total = (long)COLS * H;
        for (int c = 0; c < ncmd && wi < nw && out < total; c++) {
            int v = (int8_t)cmd[c];
            if (v == 0) {
                long k = be16(wd + 2 * wi++);
                for (long j = 0; j < k && wi < nw && out < total; j++) col[out++] = be16(wd + 2 * wi++);
            } else if (v == 1) {
                if (wi + 1 >= nw) break;
                long k = be16(wd + 2 * wi); uint16_t w = be16(wd + 2 * (wi + 1)); wi += 2;
                for (long j = 0; j < k && out < total; j++) col[out++] = w;
            } else if (v < 0) {
                for (int j = 0; j < -v && wi < nw && out < total; j++) col[out++] = be16(wd + 2 * wi++);
            } else {
                uint16_t w = be16(wd + 2 * wi++);
                for (int j = 0; j < v && out < total; j++) col[out++] = w;
            }
        }
        for (long i = 0; i < out; i++) {                          /* column by column, 16 px wide */
            int x = (int)(i / H) * 16, y = (int)(i % H);
            for (int k = 0; k < 16; k++)
                if (col[i] & (0x8000 >> k)) img->px[y * W + x + k] |= (uint8_t)(1 << plane);
        }
        plane++;
        p += 8 + n + (n & 1);
    }
    free(col);
    for (int i = 0; i < W * H; i++) img->px[i] = (uint8_t)(16 + img->px[i]);
    return plane > 0;
}

/* for the Amiga intro/endings (seq_amiga.c): a file of the floppy, a picture with raw indices 0..31 */
uint8_t *amiga_file(const char *path, long *len) { return adf ? adf_read(path, len) : NULL; }
int amiga_picture(const char *path, Image *img, uint16_t *pal)
{
    long n;
    uint8_t *d = amiga_file(path, &n);
    int ok = d && gfx_decode(d, n, img, pal);
    free(d);
    if (ok) for (int i = 0; i < img->w * img->h; i++) img->px[i] -= 16;
    return ok;
}

static uint32_t rgb12(uint16_t c) { return (uint32_t)(((c >> 8) & 15) * 17) << 16 | (((c >> 4) & 15) * 17) << 8 | (c & 15) * 17; }

/* room animations (VX2 0x1ECEC): per room frames of [long length][long back length], then records
 * [word offset][word n-1][n words XORed down a column] on the 5-plane screen (40 bytes a row, 8000 a
 * plane); frame 0 draws the picture onto the black monitor at (217,60) 64x38, the others are deltas */
static int anim_play(const uint8_t *an, long p, long end, uint8_t *scr, Image *frames, int maxf, int only_first)
{
    int f = 0;
    while (p + 8 <= end && f < maxf) {
        long ln = (long)be32(an + p), q = p + 8, ptr = 0;
        if (ln <= 0 || p + ln > end) break;
        while (q + 4 <= p + ln) {
            ptr += (int16_t)be16(an + q);
            int n = be16(an + q + 2) + 1;
            q += 4;
            for (int i = 0; i < n && q + 2 <= p + ln; i++, q += 2, ptr += 40)
                if (ptr >= 0 && ptr + 1 < 40000) { scr[ptr] ^= an[q]; scr[ptr + 1] ^= an[q + 1]; }
            ptr += 40;
        }
        if (frames) {
            Image *im = &frames[f];
            im->w = 64; im->h = 38; im->px = malloc(64 * 38);
            for (int y = 0; y < 38; y++)
                for (int x = 0; x < 64; x++) {
                    int X = 217 + x, Y = 60 + y, c = 0;
                    for (int pl = 0; pl < 5; pl++) if (scr[pl * 8000 + Y * 40 + X / 8] & (0x80 >> (X & 7))) c |= 1 << pl;
                    im->px[y * 64 + x] = (uint8_t)(16 + c);
                }
        }
        f++;
        p += ln;
        if (only_first) break;
    }
    return f;
}

static void rooms_decode(Game *g, const uint8_t *an, long alen, const uint16_t *ao)
{
    uint8_t *scr = malloc(40000);
    if (!scr) return;
    for (int k = 0; k < 12; k++) {
        memset(scr, 0, 40000);
        g->room_ami_n[k] = anim_play(an, ao[k], ao[k + 1] < alen ? ao[k + 1] : alen, scr, g->room_ami[k], 12, 0);
    }
    /* doors (0x1E86A): shuttle = animation 15, turbolift = 16, played over the room's first picture */
    for (int d = 0; d < 2; d++) {
        memset(scr, 0, 40000);
        anim_play(an, ao[d], ao[d + 1], scr, NULL, 1, 1);
        g->door_ami_n[d] = anim_play(an, ao[15 + d], ao[16 + d] < alen ? ao[16 + d] : alen, scr, g->door_ami[d], 16, 0);
    }
    free(scr);
}

int amiga_load(Game *g)
{
    DIR *dir = opendir(g->datadir);
    char path[1024] = "";
    if (dir) {
        struct dirent *e;
        while ((e = readdir(dir))) {
            size_t n = strlen(e->d_name);
            if (n > 4 && (!strcmp(e->d_name + n - 4, ".adf") || !strcmp(e->d_name + n - 4, ".ADF"))) {
                snprintf(path, sizeof path, "%s/%s", g->datadir, e->d_name);
                break;
            }
        }
        closedir(dir);
    }
    if (!path[0]) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); adf_len = ftell(f); fseek(f, 0, SEEK_SET);
    adf = malloc(adf_len);
    if (!adf || fread(adf, 1, adf_len, f) != (size_t)adf_len) { fclose(f); free(adf); adf = NULL; return 0; }
    fclose(f);
    long n;
    uint8_t *d = adf_read("graphics/Panel.gfx", &n);         /* the cockpit; its palette is the game's */
    int ok = d && gfx_decode(d, n, &g->ui.bg_ami, ami_pal);
    free(d);
    /* the in-game palette: Misc/Objects/Hall agree (Panel differs in 5 entries, its own artwork) */
    {
        uint16_t pal_panel[32];
        memcpy(pal_panel, ami_pal, sizeof pal_panel);
        Image misc = {0};
        d = adf_read("graphics/Misc.gfx", &n);
        if (d && gfx_decode(d, n, &misc, ami_pal)) g->ui.misc_ami = misc; else memcpy(ami_pal, pal_panel, sizeof ami_pal);
        free(d);
    }
    {                                                              /* masks: index 1 = drawn */
        static const char *mn[2] = { "graphics/MiscMask.gfx", "graphics/ObjMask.gfx" };
        Image *mi[2] = { &g->ui.miscm_ami, &g->ui.objm_ami };
        for (int k = 0; k < 2; k++) {
            d = adf_read(mn[k], &n);
            if (d && gfx_decode(d, n, mi[k], NULL))
                for (int i = 0; i < 320 * 200; i++) mi[k]->px[i] = mi[k]->px[i] != 16;
            free(d);
        }
    }
    d = adf_read("graphics/Closeup.gfx", &n);
    if (d) gfx_decode(d, n, &g->ui.closeup_ami, NULL);
    free(d);
    d = adf_read("graphics/Objects.gfx", &n);
    if (d && gfx_decode(d, n, &g->ui.objs_ami, NULL)) {           /* item icons (column-major by item code) */
        Image *o = &g->objs_ami3d;                                 /* copy for the 3D floor: black clear */
        o->w = 320; o->h = 200; o->px = malloc(320 * 200);
        for (int i = 0; i < 320 * 200; i++) o->px[i] = g->ui.objs_ami.px[i] == 16 ? 255 : g->ui.objs_ami.px[i];
    }
    free(d);
    /* robots: Robot1..3 = types 0-12, 13-25, 26-32 (VX2 0x1A9B4); per index i: near frames 32x34 at
     * x (i%3)*96 + 32k, y (i/3)*35; small 24x21 at x 24i, y 179; tiny 16x10 at x 304, y 11i (0x1DF9A);
     * colour 16 (stored as 32) is clear (plane 4 inverted into the mask). Rebuilt like a DOS guard sheet: near frames at
     * x 24/56/88 (the hit boxes count from there), tiny at x 120, small at x 136. */
    for (int sh = 0; sh < 3; sh++) {
        char nm[32];
        snprintf(nm, sizeof nm, "graphics/Robot%d.gfx", sh + 1);
        Image rs = {0};
        d = adf_read(nm, &n);
        if (d && gfx_decode(d, n, &rs, NULL)) {
            int first = sh * 13, cnt = sh < 2 ? 13 : 7;
            if (sh == 2) {                                 /* explosion: index 12 of Robot3 (0x1DEA2: slot 8) */
                Image *b = &g->blast_ami;
                b->w = 96; b->h = 34; b->px = malloc(96 * 34);
                for (int y = 0; y < 34; y++)
                    for (int x = 0; x < 96; x++) { uint8_t c = rs.px[(140 + y) * 320 + x]; b->px[y * 96 + x] = c == 32 ? 255 : c; }
            }
            for (int i = 0; i < cnt; i++) {
                Image *gi = &g->guards_ami[first + i];
                gi->w = 160; gi->h = 34; gi->px = malloc(160 * 34);
                memset(gi->px, 255, 160 * 34);
#define AMI_PUT(dx, dy, sx, sy) do { uint8_t c_ = rs.px[(sy) * 320 + (sx)]; \
                                     if (c_ != 32) gi->px[(dy) * 160 + (dx)] = c_; } while (0)
                for (int k = 0; k < 3; k++)
                    for (int y = 0; y < 34; y++)
                        for (int x = 0; x < 32; x++) AMI_PUT(24 + 32 * k + x, y, (i % 3) * 96 + 32 * k + x, (i / 3) * 35 + y);
                for (int y = 0; y < 10; y++)
                    for (int x = 0; x < 16; x++) AMI_PUT(120 + x, y, 304 + x, 11 * i + y);
                for (int y = 0; y < 21; y++)
                    for (int x = 0; x < 24 && 24 * i + x < 320; x++) AMI_PUT(136 + x, y, 24 * i + x, 179 + y);
#undef AMI_PUT
            }
        }
        free(d); free(rs.px);
    }
    Image hall = {0};
    d = adf_read("graphics/Hall.gfx", &n);
    ok = ok && d && gfx_decode(d, n, &hall, NULL);
    free(d);
    if (!ok) { free(adf); adf = NULL; return 0; }
    /* Amiga wall panel (front piece of Hall.gfx: band rows 19..24 / 51..56, noise rows 25..50, x 44..103) */
    {
        const int TW = 126, TH = 76, B = 12;
        Image *t = &g->wall_ami[0];
        t->w = TW; t->h = TH; t->px = malloc((size_t)TW * TH);
        for (int y = 0; y < TH; y++)
            for (int x = 0; x < TW; x++) {
                int ey = y < TH - 1 - y ? y : TH - 1 - y, c;
                if (ey < B) c = hall.px[(19 + ey / 2) * 320 + 70];
                else c = 254;                              /* noise: random per pixel, see render.c */
                t->px[y * TW + x] = (uint8_t)c;
            }
        int cnt[256] = {0}, n = 0, k = 0;              /* its mix: colours 7/5/4 about a third each */
        for (int y = 25; y <= 50; y++) for (int x = 44; x <= 103; x++) { cnt[hall.px[y * 320 + x]]++; n++; }
        for (int c = 0; c < 256 && k < 256; c++) for (int j = 0; j < cnt[c] * 256 / n && k < 256; j++) g->noise_ami[k++] = (uint8_t)c;
        while (k < 256) { g->noise_ami[k] = g->noise_ami[k - 1]; k++; }
        /* doorway: the DOS doorway piece in Amiga colours (bands and noise blue, the leaves grey) */
        static const uint8_t map[16] = { 16, 23, 21, 19, 20, 22, 21, 19, 18, 22, 21, 20, 21, 18, 17, 19 };
        Image *v = &g->wall_ami[1], *dv = &g->wall_dos[1];
        v->w = dv->w; v->h = dv->h; v->px = malloc((size_t)v->w * v->h);
        for (int y = 0; y < v->h; y++) {
            int l = -1, r = -2;                                    /* the white leaves of this row */
            for (int x = 0; x < v->w; x++) if (dv->px[y * v->w + x] == 15) { if (l < 0) l = x; r = x; }
            for (int x = 0; x < v->w; x++) {
                uint8_t c = dv->px[y * v->w + x];
                v->px[y * v->w + x] = c == 255 ? 255 : (x >= l && x <= r && c != 15) ? 18 : map[c & 15];
            }
        }
    }
    g->hall_ami = hall;                                /* kept for the classic view */
    /* sounds: VSounds + the effect tables in VX2's data hunk, found by the sample offset table (26 words
     * from 0 rising to the length of VSounds); effects at +0x34, robot attacks at -0x138, rooms at -0x1F02 */
    long vlen, xlen;
    uint8_t *vs = adf_read("sound/VSounds", &vlen), *vx = adf_read("VX2", &xlen);
    if (vx) {                                          /* classic view: the corridor piece table (VX2 0x21C94), */
        static const uint8_t sel[17] = { 10, 20, 0, 40, 50, 30, 70, 60, 90, 100, 80, 120, 130, 110, 150, 160, 140 };
        for (long o = 180; o + 17 <= xlen && !g->ami_classic; o++)       /* found by its selection table */
            if (!memcmp(vx + o, sel, 17)) {
                for (int k = 0; k < 18; k++)
                    for (int w = 0; w < 5; w++) g->ami_piece[k][w] = (int16_t)be16(vx + o - 180 + k * 10 + w * 2);
                g->ami_classic = 1;
            }
    }
    if (vs && vx && vlen < 65536) {
        for (long p = 0x1F02; p + 0x34 + 520 <= xlen; p += 2) {
            if (be16(vx + p) || be16(vx + p + 50) != vlen) continue;
            int ok2 = 1;
            for (int i = 1; i < 26 && ok2; i++) ok2 = be16(vx + p + 2 * i) > be16(vx + p + 2 * i - 2);
            if (!ok2) continue;
            uint16_t off[26], fx[52 * 5];
            for (int i = 0; i < 26; i++) off[i] = be16(vx + p + 2 * i);
            for (int i = 0; i < 52 * 5; i++) fx[i] = be16(vx + p + 0x34 + 2 * i);
            for (int i = 0; i < 33; i++) g->ami_robot_fx[i] = (uint8_t)be16(vx + p - 0x138 + 2 * i);
            /* circuit board chips (0x21C32, table 0x256C8 = +0x173C from the offsets, 13 x 7 words) */
            if (p + 0x173C + 13 * 14 <= xlen)
                for (int i = 0; i < 13; i++)
                    for (int k = 0; k < 7; k++) g->amiga_chips[i][k] = be16(vx + p + 0x173C + i * 14 + 2 * k);
            for (int i = 0; i < 9; i++) g->ami_room_fx[i] = (uint8_t)be16(vx + p - 0x1F02 + 2 * i);
            snd_amiga_data((const int8_t *)vs, vlen, off, fx);
            /* room pictures: graphics/Animations, offsets at -0x72 (VX2 0x23F1A) */
            long alen;
            uint8_t *an = adf_read("graphics/Animations", &alen);
            if (an) { uint16_t ao[19]; for (int i = 0; i < 19; i++) ao[i] = be16(vx + p - 0x72 + 2 * i); rooms_decode(g, an, alen, ao); }
            free(an);
            g->have_amiga_snd = 1;
            break;
        }
    }
    free(vs); free(vx);
    /* intro/endings (seq_amiga.c): the programs and their music must be on the floppy */
    {
        static const char *need[] = { "IX2", "EX2", "WX2", "sound/IE.snd", "sound/End.snd" };
        int ok3 = 1;
        for (int i = 0; i < 5; i++) ok3 &= adf_find(need[i]) >= 0;
        g->have_amiga_intro = ok3;
    }
    for (int i = 0; i < 16; i++) dos_rgb[i] = ega_rgb[i];
    g->have_amiga = 1;
    printf("[viper] Amiga graphics from %s\n", path);
    return 1;
}

/* style 0 DOS, 1 Amiga: colour table, cockpit background, wall textures */
void amiga_style(Game *g, int amiga)
{
    if (amiga && !g->have_amiga) amiga = 0;
    g->style = amiga;
    g->ui.ami = amiga;
    g_seq_amiga = amiga && g->have_amiga_intro;
    snd_set_style(amiga && g->have_amiga_snd);
    g->ami_room_playing = -1;
    for (int i = 0; i < 32; i++) ega_rgb[16 + i] = rgb12(ami_pal[i]);
    if (!g->have_amiga) return;
    for (int i = 0; i < 16; i++) {
        if (!amiga) { ega_rgb[i] = dos_rgb[i]; continue; }
        int best = 0, bd = 1 << 30;                               /* nearest Amiga colour */
        for (int k = 0; k < 32; k++) {
            uint32_t a = dos_rgb[i], b = rgb12(ami_pal[k]);
            int dr = (int)((a >> 16) & 255) - (int)((b >> 16) & 255), dg = (int)((a >> 8) & 255) - (int)((b >> 8) & 255),
                db = (int)(a & 255) - (int)(b & 255), dd = dr * dr * 3 + dg * dg * 4 + db * db * 2;
            if (dd < bd) { bd = dd; best = k; }
        }
        ega_rgb[i] = rgb12(ami_pal[best]);
    }
    g->wall_tex = amiga ? g->wall_ami[0] : g->wall_dos[0];
    g->noise_lut = amiga ? g->noise_ami : g->noise_dos;
    g->wall_tex_v = amiga ? g->wall_ami[1] : g->wall_dos[1];
    ui_set_background(g);
}
