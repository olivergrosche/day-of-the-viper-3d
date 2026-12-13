/* Day of the Viper – access to the original program file (VIPER.EXE / ENEMY.PE).
 * The port reads its tables (maze scripts, item table, ...) straight from the user's copy, so no game
 * data lives in this repository. Handles plain MZ files and Microsoft EXEPACK (same algorithm as
 * tools/decompress.py). Addresses are linear in the load image (load segment 0), as in labels.csv. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "viper.h"

static uint8_t *g_img;
static long g_len;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* EXEPACK: data = whole file, img = load image (after the MZ header). Returns unpacked image. */
static uint8_t *exepack_unpack(const uint8_t *img, long img_len, int cs, int ip, long *out_len)
{
    long hdr = (long)cs * 16;
    if (hdr + 18 > img_len) return NULL;
    const uint8_t *f = img + hdr;
    int dest_len, skip_len, sig;
    if (ip == 0x12) { dest_len = rd16(f + 12); skip_len = rd16(f + 14); sig = rd16(f + 16); }
    else            { dest_len = rd16(f + 12); skip_len = 1;            sig = rd16(f + 14); }
    if (sig != 0x4252) return NULL;                  /* 'RB' */
    long packed = hdr - (long)(skip_len - 1) * 16;
    long size = (long)dest_len * 16 > packed ? (long)dest_len * 16 : packed;
    uint8_t *out = calloc(1, (size_t)size);
    if (!out) return NULL;
    memcpy(out, img, (size_t)packed);
    long src = packed, dst = (long)dest_len * 16;
    for (int i = 0; i < 16 && out[src - 1] == 0xFF; i++) src--;
    for (;;) {
        if (src < 3) { free(out); return NULL; }
        int cmd = out[src - 1];
        long n = out[src - 2] << 8 | out[src - 3];
        src -= 3;
        if ((cmd & 0xFE) == 0xB0) {
            int fill = out[--src];
            dst -= n;
            if (dst < 0) { free(out); return NULL; }
            memset(out + dst, fill, (size_t)n);
        } else if ((cmd & 0xFE) == 0xB2) {
            dst -= n; src -= n;
            if (dst < 0 || src < 0) { free(out); return NULL; }
            memmove(out + dst, out + src, (size_t)n);
        } else { free(out); return NULL; }
        if (cmd & 1) break;
    }
    *out_len = (long)dest_len * 16;
    return out;
}

static int load_one(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)len);
    if (!d || fread(d, 1, (size_t)len, fp) != (size_t)len) { fclose(fp); free(d); return 0; }
    fclose(fp);
    if (len < 0x40 || d[0] != 'M' || d[1] != 'Z') { free(d); return 0; }
    long last = rd16(d + 2), pages = rd16(d + 4), hdr = (long)rd16(d + 8) * 16;
    long end = pages * 512 - (last ? 512 - last : 0);
    if (end > len) end = len;
    int ip = rd16(d + 0x14), cs = rd16(d + 0x16);
    const uint8_t *img = d + hdr;
    long img_len = end - hdr;
    long out_len = 0;
    uint8_t *un = exepack_unpack(img, img_len, cs, ip, &out_len);
    if (un) { g_img = un; g_len = out_len; }
    else {
        g_img = malloc((size_t)img_len);
        memcpy(g_img, img, (size_t)img_len);
        g_len = img_len;
    }
    free(d);
    /* known build? DGROUP at 0x18D40 starts with the MSC copyright, 25 maze scripts end with -1 */
    if (g_len < EXE_DS + 0x6700 || memcmp(g_img + EXE_DS + 8, "MS Run-Time Library", 19) != 0) {
        free(g_img); g_img = NULL; g_len = 0;
        return 0;
    }
    int ends = 0;
    for (long o = 0x515E; o < 0x6700; o += 2) ends += exe_u16(EXE_DS + o) == 0xFFFF;
    if (ends != 25) { free(g_img); g_img = NULL; g_len = 0; return 0; }
    return 1;
}

int exe_load(const char *datadir)
{
    static const char *names[] = { "VIPER.EXE", "ENEMY.PE", "viper.exe", "enemy.pe" };
    char path[600];
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "%s/%s", datadir, names[i]);
        if (load_one(path)) return 1;
    }
    return 0;
}

uint16_t exe_u16(long lin)
{
    if (!g_img || lin < 0 || lin + 1 >= g_len) return 0;
    return rd16(g_img + lin);
}

const char *exe_str(long lin)
{
    if (!g_img || lin < 0 || lin >= g_len) return "";
    return (const char *)g_img + lin;
}
