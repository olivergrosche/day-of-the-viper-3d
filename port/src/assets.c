/* Loaders for the original Day of the Viper data files.
 * Formats: see REVERSE.md ("SDW picture format", GUARDS, MAZES). */
#include "viper.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* screen colours of the 16 picture colours. The game programs the EGA palette registers itself
 * (0x0226E -> 0x13252 with the table DS:0x4E80, the same for the EGA and VGA settings); in the 200-line
 * mode 0Dh a register value is read CGA-like: bits 0-2 = blue/green/red, bit 4 = intensity, and plain
 * red+green is shown as brown. Filled by palette_from_exe(); the EGA default is only the fallback. */
uint32_t ega_rgb[48] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

void palette_from_exe(void)
{
    for (int i = 0; i < 16; i++) {
        int v = exe_u16(EXE_DS + 0x4E80 + i * 2) & 0x3F;
        int r = (v >> 2) & 1, gr = (v >> 1) & 1, b = v & 1, in = (v >> 4) & 1;
        uint32_t R = r * 0xAA + in * 0x55, G = gr * 0xAA + in * 0x55, B = b * 0xAA + in * 0x55;
        if (r && gr && !b && !in) G = 0x55;                  /* brown */
        ega_rgb[i] = R << 16 | G << 8 | B;
    }
}

static uint8_t *read_file(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(*len ? *len : 1);
    if (fread(buf, 1, *len, f) != (size_t)*len) { free(buf); fclose(f); return NULL; }
    fclose(f);
    return buf;
}

/* Rows are stored bottom-up; runs wrap at width. */
static void put_runs_bottom_up(Image *img, int *pos, int colour, int count)
{
    int total = img->w * img->h;
    while (count-- > 0 && *pos < total) {
        int x = *pos % img->w, yb = *pos / img->w;
        img->px[(img->h - 1 - yb) * img->w + x] = (uint8_t)colour;
        (*pos)++;
    }
}

int img_load_sdw(Image *img, const char *path)
{
    long len;
    uint8_t *d = read_file(path, &len);
    if (!d) return 0;
    img->w = 320; img->h = 200;
    img->px = calloc(320 * 200, 1);
    int pos = 0;
    for (long i = 0; i + 2 < len + 2 && i < len; i += 3) {
        int b = d[i], n1 = i + 1 < len ? d[i + 1] : 0, n2 = i + 2 < len ? d[i + 2] : 0;
        put_runs_bottom_up(img, &pos, b >> 4, n1);
        put_runs_bottom_up(img, &pos, b & 15, n2);
    }
    free(d);
    return 1;
}

int img_load_guard(Image *img, const char *path)
{
    long len;
    uint8_t *d = read_file(path, &len);
    if (!d || len < 4) { free(d); return 0; }
    int npairs = d[0] | d[1] << 8, w = d[2] | d[3] << 8;
    long total = 0;
    for (int i = 0; i < npairs && 5 + 2 * i < len; i++) total += d[5 + 2 * i];
    img->w = w;
    img->h = (int)((total + w - 1) / w);
    img->px = calloc((size_t)img->w * img->h, 1);
    int pos = 0;
    for (int i = 0; i < npairs && 5 + 2 * i < len; i++)
        put_runs_bottom_up(img, &pos, d[4 + 2 * i], d[5 + 2 * i]);
    for (int i = 0; i < img->w * img->h; i++)
        if (img->px[i] == 0) img->px[i] = 255;           /* colour 0 = transparent */
    free(d);
    return 1;
}

void img_crop(Image *dst, const Image *src, int x, int y, int w, int h)
{
    dst->w = w; dst->h = h;
    dst->px = malloc((size_t)w * h);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int sx = x + i, sy = y + j;
            dst->px[j * w + i] = (sx < src->w && sy < src->h) ? src->px[sy * src->w + sx] : 0;
        }
}

void img_free(Image *img)
{
    free(img->px);
    img->px = NULL;
}

/* MAZEn.SDW: 39x21 big-endian u16 */
int maze_load(Maze *m, const char *path)
{
    long len;
    uint8_t *d = read_file(path, &len);
    if (!d || len < MAZE_W * MAZE_H * 2) { free(d); return 0; }
    memset(m, 0, sizeof *m);
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            int i = (y * MAZE_W + x) * 2;          /* template MAZE<n>.SDW is big endian */
            m->cell[y][x] = (uint16_t)(d[i] << 8 | d[i + 1]);
        }
    free(d);
    return 1;
}

int maze_solid(const Maze *m, int x, int y)
{
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return 1;
    int c = m->cell[y][x] & 15;
    return c == 0 || c == 1;          /* doors and rooms are open; who may enter them is game.c's rule */
}
