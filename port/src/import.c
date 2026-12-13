/* import.c – takes the player's own copy of the game into the port's data folder.
 * Accepted: the DOS game folder (the one with VIPER.EXE / ENEMY.PE and PICS, MAZES, GUARDS, MSGS, VIPER.MUS,
 * ADLIB.DAT) anywhere below a search root, a ZIP that contains it (e.g. an archive of the floppy or a
 * GOG/eXo style package; stored or deflated entries), and optionally the Amiga floppy image (*.adf) for the
 * Amiga style. Nothing of the game is part of the port; this only copies what the player has. */
#include "viper.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <zlib.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p, 0775)
#endif

static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static long fsize(const char *p) { struct stat st; return stat(p, &st) == 0 ? (long)st.st_size : -1; }

static int ends_with_ci(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    if (b > a) return 0;
    for (size_t i = 0; i < b; i++) if (tolower((unsigned char)s[a - b + i]) != tolower((unsigned char)suf[i])) return 0;
    return 1;
}

static void mkdirs(const char *path)
{
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/' || *p == '\\') { char c = *p; *p = 0; if (!is_dir(tmp)) MKDIR(tmp); *p = c; }
    if (!is_dir(tmp)) MKDIR(tmp);
}

/* the DOS game is complete enough for the port */
int import_data_ok(const char *dir)
{
    static const char *need[] = { "PICS/HALL1.SDW", "PICS/MAINSCRN.SDW", "PICS/OBJS.SDW", "MAZES", "GUARDS", NULL };
    char p[1100];
    for (int i = 0; need[i]; i++) { snprintf(p, sizeof p, "%s/%s", dir, need[i]); if (!exists(p)) return 0; }
    static const char *exes[] = { "VIPER.EXE", "ENEMY.PE", "viper.exe", "enemy.pe", NULL };
    for (int i = 0; exes[i]; i++) { snprintf(p, sizeof p, "%s/%s", dir, exes[i]); if (exists(p)) return 1; }
    return 0;
}

/* an Amiga floppy image of the game: 901120 bytes, OFS, volume "Viper" or the files VX2 and IX2 in the root */
int import_is_viper_adf(const char *path)
{
    if (fsize(path) != 901120) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char b[512];
    int ok = fseek(f, 880L * 512, SEEK_SET) == 0 && fread(b, 1, 512, f) == 512;
    fclose(f);
    if (!ok) return 0;
    int n = b[432];
    char name[32] = "";
    for (int i = 0; i < n && i < 30; i++) name[i] = (char)tolower(b[433 + i]);
    return strstr(name, "viper") != NULL;
}

static int copy_file(const char *src, const char *dst)
{
    FILE *a = fopen(src, "rb");
    if (!a) return 0;
    FILE *b = fopen(dst, "wb");
    if (!b) { fclose(a); return 0; }
    char buf[65536];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) { ok = 0; break; }
    fclose(a);
    if (fclose(b) != 0) ok = 0;
    return ok;
}

static int copy_tree(const char *src, const char *dst, int depth)
{
    DIR *d = opendir(src);
    if (!d) return 0;
    mkdirs(dst);
    struct dirent *e;
    int ok = 1;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char s[1100], t[1100];
        snprintf(s, sizeof s, "%s/%s", src, e->d_name);
        snprintf(t, sizeof t, "%s/%s", dst, e->d_name);
        if (is_dir(s)) { if (depth < 3) ok &= copy_tree(s, t, depth + 1); }
        else ok &= copy_file(s, t);
    }
    closedir(d);
    return ok;
}

/* ---- ZIP (central directory; stored and deflated entries, no ZIP64) ---- */
static unsigned u16le(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned long u32le(const unsigned char *p) { return (unsigned long)p[0] | p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24; }

static int zip_extract_entry(FILE *f, unsigned long loc, int method, unsigned long csize, unsigned long usize, const char *dst)
{
    unsigned char h[30];
    if (fseek(f, (long)loc, SEEK_SET) != 0 || fread(h, 1, 30, f) != 30 || u32le(h) != 0x04034B50) return 0;
    if (fseek(f, (long)(loc + 30 + u16le(h + 26) + u16le(h + 28)), SEEK_SET) != 0) return 0;
    unsigned char *in = malloc(csize ? csize : 1), *out = malloc(usize ? usize : 1);
    int ok = in && out && fread(in, 1, csize, f) == csize;
    if (ok && method == 0) memcpy(out, in, usize < csize ? usize : csize);
    else if (ok && method == 8) {
        z_stream z;
        memset(&z, 0, sizeof z);
        z.next_in = in; z.avail_in = (uInt)csize; z.next_out = out; z.avail_out = (uInt)usize;
        ok = inflateInit2(&z, -MAX_WBITS) == Z_OK;
        if (ok) { int r = inflate(&z, Z_FINISH); ok = (r == Z_STREAM_END || r == Z_OK) && z.total_out == usize; inflateEnd(&z); }
    } else ok = 0;
    if (ok) {
        char dir[1100];
        snprintf(dir, sizeof dir, "%s", dst);
        char *sl = strrchr(dir, '/');
        if (sl) { *sl = 0; mkdirs(dir); }
        FILE *o = fopen(dst, "wb");
        ok = o && fwrite(out, 1, usize, o) == usize;
        if (o && fclose(o) != 0) ok = 0;
    }
    free(in); free(out);
    return ok;
}

/* returns bit 1 = game extracted, bit 2 = an Amiga image extracted */
static int zip_import(const char *zip, const char *dst)
{
    FILE *f = fopen(zip, "rb");
    if (!f) return 0;
    long len = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    long tail = len < 66000 ? len : 66000;
    unsigned char *t = malloc(tail > 0 ? tail : 1);
    int res = 0;
    if (len > 22 && t && fseek(f, len - tail, SEEK_SET) == 0 && fread(t, 1, tail, f) == (size_t)tail) {
        long e = -1;
        for (long i = tail - 22; i >= 0; i--) if (u32le(t + i) == 0x06054B50) { e = i; break; }
        if (e >= 0) {
            unsigned n = u16le(t + e + 10);
            unsigned long cdsize = u32le(t + e + 12), cdoff = u32le(t + e + 16);
            unsigned char *cd = malloc(cdsize ? cdsize : 1);
            if (cd && fseek(f, (long)cdoff, SEEK_SET) == 0 && fread(cd, 1, cdsize, f) == cdsize) {
                char prefix[512] = "";
                int have_prefix = 0;
                for (int pass = 0; pass < 2; pass++) {           /* 0: find the game folder, 1: extract */
                    unsigned long p = 0;
                    for (unsigned i = 0; i < n && p + 46 <= cdsize; i++) {
                        if (u32le(cd + p) != 0x02014B50) break;
                        int method = u16le(cd + p + 10);
                        unsigned long csz = u32le(cd + p + 20), usz = u32le(cd + p + 24), loc = u32le(cd + p + 42);
                        unsigned nl = u16le(cd + p + 28), xl = u16le(cd + p + 30), cl = u16le(cd + p + 32);
                        char name[512];
                        unsigned k = nl < sizeof name - 1 ? nl : sizeof name - 1;
                        memcpy(name, cd + p + 46, k); name[k] = 0;
                        for (char *c = name; *c; c++) if (*c == '\\') *c = '/';
                        p += 46 + nl + xl + cl;
                        if (pass == 0) {
                            if (!have_prefix && ends_with_ci(name, "PICS/HALL1.SDW")) {
                                size_t pl = strlen(name) - strlen("PICS/HALL1.SDW");
                                memcpy(prefix, name, pl); prefix[pl] = 0; have_prefix = 1;
                            }
                            continue;
                        }
                        if (name[0] == 0 || name[strlen(name) - 1] == '/') continue;
                        char out[1100];
                        int viper_name = 0;
                        for (const char *c = name; *c && !viper_name; c++) viper_name = !strncasecmp(c, "viper", 5);
                        if (ends_with_ci(name, ".adf") && usz == 901120 && viper_name) {
                            const char *base = strrchr(name, '/');
                            snprintf(out, sizeof out, "%s/%s", dst, base ? base + 1 : name);
                            if (zip_extract_entry(f, loc, method, csz, usz, out)) {
                                if (import_is_viper_adf(out)) res |= 2; else remove(out);
                            }
                        } else if (have_prefix && !strncmp(name, prefix, strlen(prefix)) && !strstr(name, "..")) {
                            snprintf(out, sizeof out, "%s/%s", dst, name + strlen(prefix));
                            if (zip_extract_entry(f, loc, method, csz, usz, out)) res |= 1;
                        }
                    }
                }
                if ((res & 1) && !import_data_ok(dst)) res &= ~1;
            }
            free(cd);
        }
    }
    free(t);
    fclose(f);
    return res;
}

/* search below root (depth levels) and bring the game and an Amiga image into dst.
 * returns bit 1 = DOS game now in dst, bit 2 = Amiga image now in dst; log gets a short report */
static int scan(const char *root, const char *dst, int depth, int have, char *log, size_t loglen)
{
    if ((have & 3) == 3) return have;
    if (is_dir(root)) {
        if (!(have & 1) && import_data_ok(root) && strcmp(root, dst)) {
            if (copy_tree(root, dst, 0) && import_data_ok(dst)) {
                have |= 1;
                snprintf(log + strlen(log), loglen - strlen(log), "game folder %s\n", root);
            }
        }
        if (depth <= 0) return have;
        DIR *d = opendir(root);
        if (!d) return have;
        struct dirent *e;
        while ((e = readdir(d)) && (have & 3) != 3) {
            if (e->d_name[0] == '.' || !strcmp(e->d_name, "Android")) continue;
            char p[1100];
            snprintf(p, sizeof p, "%s/%s", root, e->d_name);
            have = scan(p, dst, depth - 1, have, log, loglen);
        }
        closedir(d);
        return have;
    }
    if (ends_with_ci(root, ".zip")) {
        int r = zip_import(root, dst);
        if (r & ~have) snprintf(log + strlen(log), loglen - strlen(log), "zip %s\n", root);
        have |= r;
    } else if (!(have & 2) && ends_with_ci(root, ".adf") && import_is_viper_adf(root)) {
        const char *base = strrchr(root, '/');
        char out[1100];
        snprintf(out, sizeof out, "%s/%s", dst, base ? base + 1 : root);
        if (!strcmp(out, root) || copy_file(root, out)) {
            have |= 2;
            snprintf(log + strlen(log), loglen - strlen(log), "amiga image %s\n", root);
        }
    }
    return have;
}

/* what dst holds already counts; returns the same bits as scan() */
int import_from(const char *root, const char *dst, int depth, char *log, size_t loglen)
{
    mkdirs(dst);
    int have = import_data_ok(dst) ? 1 : 0;
    DIR *d = opendir(dst);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)))
            if (ends_with_ci(e->d_name, ".adf")) {
                char p[1100];
                snprintf(p, sizeof p, "%s/%s", dst, e->d_name);
                if (import_is_viper_adf(p)) have |= 2;
            }
        closedir(d);
    }
    if (log && loglen) log[0] = 0;
    char lb[2048] = "";
    have = scan(root, dst, depth, have, log ? log : lb, log ? loglen : sizeof lb);
    return have;
}
