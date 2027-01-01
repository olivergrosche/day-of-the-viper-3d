/* Game state. Floors come from the original generator (gen.c, verified against MAZE0.SAV);
 * robot behaviour, damage and combat are still placeholders (REVERSE.md "Next Tasks"). */
#include "viper.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PL_RADIUS 0.22f

static void store_robots(Game *g);
static void energy_use(Game *g, int n);
static void energy_add(Game *g, int n);
static int kill_robots_in(Game *g, int x0, int y0, int x1, int y1);
static void robot_destroyed(Game *g, int i);
static int box_with(const Game *g, int code);
static int robot_at(const Game *g, int x, int y);
static void hull_damage(Game *g, int n);
static int cell_type(const Game *g, int x, int y);
static void sound2(Game *g, int dos, int ami);
static void spawn_fx(Game *g, float x, float y);
static void snap_player(Game *g);

static void path(char *out, size_t n, const Game *g, const char *rel)
{
    snprintf(out, n, "%s/%s", g->datadir, rel);
}

void game_message(Game *g, const char *s)
{
    ui_message(g, s, 7);
}

static void find_frames(GuardGfx *gg)
{
    const Image *im = &gg->sheet;
    gg->nframes = 0;
    int x = 0;
    while (x < im->w && gg->nframes < MAX_FRAMES) {
        int empty = 1;
        for (int y = 0; y < im->h; y++) if (im->px[y * im->w + x] != 255) { empty = 0; break; }
        if (empty) { x++; continue; }
        int s = x;
        while (x < im->w) {
            int e = 1;
            for (int y = 0; y < im->h; y++) if (im->px[y * im->w + x] != 255) { e = 0; break; }
            if (e) break;
            x++;
        }
        int f = gg->nframes++;
        gg->fx[f] = s; gg->fw[f] = x - s;
        int y0 = im->h, y1 = -1;
        for (int y = 0; y < im->h; y++)
            for (int i = s; i < x; i++)
                if (im->px[y * im->w + i] != 255) { if (y < y0) y0 = y; if (y > y1) y1 = y; }
        gg->fy[f] = y0; gg->fh[f] = y1 - y0 + 1;
    }
}

int game_init(Game *g, const char *datadir)
{
    memset(g, 0, sizeof *g);
    snprintf(g->datadir, sizeof g->datadir, "%s", datadir);
    char p[640];
    Image hall, rooms;
    path(p, sizeof p, g, "PICS/HALL1.SDW");
    if (!img_load_sdw(&hall, p)) { fprintf(stderr, "cannot load %s\n", p); return 0; }
    /* wall texture (port): the original draws every wall cell as a framed panel (HALL side pieces, drawn by
     * 0x05250 from the rects 1775:0DAC) with fine 1-pixel noise. Built from the front piece (241,97)-(303,134):
     * its band (rows 97..102 from the outside in: blue, dark grey x2, blue, light blue, blue) at the top and
     * bottom (no vertical bands, like the original), inside the noise; twice the piece size so the noise stays fine and the
     * bands thin on near walls. Doors: the doorway piece (241,20) at twice its size.
     * The noise of the original is random per pixel (two greys, 54/46 %): texel 254 marks it, the renderer
     * picks the colour per wall cell and texel from the mix of rows 103..128 (no repeating tile). */
    {
        const int TW = 126, TH = 76, B = 12;        /* band rows doubled: as thick as on the near side pieces */
        Image *t = &g->wall_tex;
        t->w = TW; t->h = TH; t->px = malloc((size_t)TW * TH);
        for (int y = 0; y < TH; y++)
            for (int x = 0; x < TW; x++) {
                int ey = y < TH - 1 - y ? y : TH - 1 - y, ex = x < TW - 1 - x ? x : TW - 1 - x, c;
                (void)ex;                       /* no vertical bands: the original panels have none (only struts) */
                if (ey < B) c = hall.px[(97 + ey / 2) * hall.w + 241 + x % 63];          /* top / bottom band */
                else c = 254;                                                          /* noise */
                t->px[y * TW + x] = (uint8_t)c;
            }
        Image v;
        img_crop(&v, &hall, 241, 20, 63, 38);
        g->wall_tex_v.w = 126; g->wall_tex_v.h = 76; g->wall_tex_v.px = malloc(126 * 76);
        for (int y = 0; y < 76; y++)
            for (int x = 0; x < 126; x++) g->wall_tex_v.px[y * 126 + x] = v.px[(y / 2) * 63 + x / 2];
        img_free(&v);
    }
    {                                               /* the noise mix: 256 entries in the original's proportions */
        int cnt[256] = {0}, n = 0;
        for (int y = 103; y <= 128; y++) for (int x = 241; x <= 303; x++) { cnt[hall.px[y * hall.w + x]]++; n++; }
        int k = 0;
        for (int c = 0; c < 256 && k < 256; c++) for (int j = 0; j < cnt[c] * 256 / n && k < 256; j++) g->noise_dos[k++] = (uint8_t)c;
        while (k < 256) { g->noise_dos[k] = g->noise_dos[k - 1]; k++; }
        g->noise_lut = g->noise_dos;
    }
    g->hall_dos[0] = hall;                          /* kept for the classic view */
    path(p, sizeof p, g, "PICS/HALL2.SDW");
    if (!img_load_sdw(&g->hall_dos[1], p)) g->hall_dos[1] = hall;
    g->wall_dos[0] = g->wall_tex; g->wall_dos[1] = g->wall_tex_v;

    path(p, sizeof p, g, "PICS/ROOMS.SDW");
    if (!img_load_sdw(&rooms, p)) { fprintf(stderr, "cannot load %s\n", p); return 0; }
    for (int i = 0; i < 12; i++)                     /* 4x3 grid, 64x38 cells, 1 px yellow border */
        img_crop(&g->room_tex[i], &rooms, 1 + (i % 4) * 65, 1 + (i / 4) * 39, 64, 38);
    g->rooms_sheet = rooms;                          /* kept: turbolift panel, keypad, door frames */

    path(p, sizeof p, g, "PICS/BLAST.SDW");    /* explosions: 4 frames 32x34; robot-sheet format (0x00F20) */
    if (!img_load_guard(&g->blast, p)) { fprintf(stderr, "cannot load %s\n", p); return 0; }
    path(p, sizeof p, g, "PICS/OBJS.SDW");
    if (!img_load_sdw(&g->objs, p)) { fprintf(stderr, "cannot load %s\n", p); return 0; }
    for (int i = 0; i < g->objs.w * g->objs.h; i++)
        if (g->objs.px[i] == 0) g->objs.px[i] = 255;

    for (int i = 0; i < 33; i++) {
        snprintf(p, sizeof p, "%s/GUARDS/GUARD%d.SDW", g->datadir, i);
        if (!img_load_guard(&g->guards[i].sheet, p)) { fprintf(stderr, "cannot load %s\n", p); return 0; }
        find_frames(&g->guards[i]);
    }
    if (!exe_load(g->datadir)) {
        fprintf(stderr, "VIPER.EXE / ENEMY.PE (original program) not found or unknown in %s\n", g->datadir);
        return 0;
    }
    palette_from_exe();
    /* randomize 0x01ED6: 15-bit seed; the original then uses 8 numbers before generating floor 0
     * (measured: MAZE0.SAV = seed 2783 + 8). VIPER_SEED=n makes a game reproducible. */
    const char *env = getenv("VIPER_SEED");
    g->seed = env ? (unsigned)strtoul(env, NULL, 0) & 0x7FFF : (unsigned)time(NULL) & 0x7FFF;
    ms_srand(g->seed);
    for (int i = 0; i < 8; i++) ms_rand();
    if (!ui_init(g)) return 0;
    amiga_load(g);                      /* optional: an Amiga floppy image in the data folder (F9) */
    amiga_style(g, 0);
    g->floor = -1;
    g->pl.energy = GAUGE_MAX;           /* new_game fills the gauge to 131 (f_0B7B0(0x83)) */
    g->pl.damage = 0;
    /* new_game 0x02DC8: circuit board 1 = working, 2 = damaged (communicator, computer interface and
     * disk controller damaged); blue disruptor and blue deflector installed; empty holding boxes */
    static const int chips0[13] = { 0, 0, 0, 0, 0, 2, 2, 0, 1, 1, 2, 1, 1 };
    memcpy(g->chip, chips0, sizeof g->chip);
    g->weapon_level = 1;
    g->shield_level = 1;
    game_load_floor(g, 0);
    g->ui.lmode = 1;                    /* port addition: the plotter is shown from the start */
    game_plot(g, (int)g->pl.x, (int)g->pl.y, 1);
    return 1;
}

/* ---- items (use = double click, dispatcher 0x0CD78) ---- */
static int add_capped(float *v, float n, int up)
{
    if (up) { *v += n; if (*v > GAUGE_MAX) *v = GAUGE_MAX; }
    else    { *v -= n; if (*v < 0) *v = 0; }
    return 1;
}

/* returns what stays in the slot afterwards: 0 = used up, the same code = not usable, another code =
 * swapped (the old weapon/shield goes into the slot) */
int game_use_item(Game *g, int code)
{
    static const int amount_n[5] = { 6, 8, 20, 40, 40 }, amount_k[5] = { 6, 14, 26, 50, 120 };
    static const int crystal_msg[5] = { 0x730D, 0x7326, 0x7340, 0x735B, 0x7373 };
    static const int pistol_msg[6] = { 0x738D, 0x73A6, 0x73C0, 0x73DB, 0x73F3, 0x740D };
    static const int shield_msg[6] = { 0x7428, 0x743E, 0x7455, 0x746D, 0x7482, 0x7839 };
    if (code >= 0x0B && code <= 0x0F) {               /* energy crystals 0x0D68A.. */
        int i = code - 0x0B, n = game_random(amount_n[i]) + amount_k[i];
        snd_energy((int)g->pl.energy, n);               /* rising tone while the bar fills (0x0B7B0) */
        add_capped(&g->pl.energy, (float)n, 1);
        game_asound(g, 0x1C);                           /* Amiga 0x1BD1A */
        ui_message(g, exe_str(EXE_DS + crystal_msg[i]), 7);
        return 0;
    }
    if (code >= 0x36 && code <= 0x3A) {               /* damage repair pods 0x0EAA8.. */
        int i = code - 0x36, n = game_random(amount_n[i]) + amount_k[i];
        snd_energy(GAUGE_MAX - (int)g->pl.damage, n);   /* 0x0B956: the same tone, from 946 Hz - damage */
        add_capped(&g->pl.damage, (float)n, 0);
        game_asound(g, 0x33);                           /* Amiga 0x1CBC4 */
        ui_message(g, exe_str(EXE_DS + 0x7754), 7);
        return 0;
    }
    if (code >= 0x10 && code <= 0x15) {               /* disruptors / prototype: 0x07B24 swaps */
        int old = weapon_item(g->weapon_level);
        g->weapon_level = code - 0x0F;
        game_asound(g, 0x1D);                           /* Amiga 0x1BD8A */
        ui_message(g, exe_str(EXE_DS + pistol_msg[code - 0x10]), 7);
        return old;
    }
    if ((code >= 0x16 && code <= 0x1A) || code == 0x42) {   /* shields: 0x07C40 swaps */
        int old = shield_item(g->shield_level);
        int lv = code == 0x42 ? 6 : code - 0x15;
        g->shield_level = lv;
        game_asound(g, 0x17);                           /* Amiga 0x1BE00 */
        ui_message(g, exe_str(EXE_DS + shield_msg[lv - 1]), 7);
        return old;
    }
    if (code >= 0x45 && code <= 0x51) {               /* circuit modules 0x0C196 */
        int i = code - 0x45;
        if (g->chip[i] == 1) { ui_message(g, exe_str(EXE_DS + 0x7140), 0xD); return code; }
        add_capped(&g->pl.energy, 1, 0);
        g->chip[i] = 1;
        game_asound(g, 0x23); game_asound(g, -0x25);    /* Amiga 0x1CC7A */
        g->ui.lmode = 3;                                /* the circuit board is shown */
        return 0;
    }
    if (code >= 0x06 && code <= 0x0A) {               /* data disks 0x0D0E0..: onto the hard disk */
        int sec = code - 6;
        static const int msg[5] = { 0x721A, 0x724A, 0x727B, 0x72AD, 0x72DC };
        if (g->chip[10] != 1) { ui_message(g, exe_str(EXE_DS + 0x7233), 0xD); return code; }  /* DISK CONTROLLER NEEDED. */
        if (g->hdd[sec] > 4) return code;
        g->hdd[sec]++;
        game_sound(g, SND_HDD);                         /* 0x0C03C per hard disk bar */
        add_capped(&g->pl.energy, 1, 0);
        ui_message(g, exe_str(EXE_DS + msg[sec]), 7);
        return 0;
    }
    if (code == 0x2C) {                                 /* COMBINATION 0x0E576: note n -> storage room n */
        if (g->combo_n < 51) {
            int n = g->combo_n;
            unsigned b = (unsigned)(n / 5 + 1) % 100, f = (unsigned)(n % 5 + 1) % 10;
            unsigned r1 = (unsigned)game_random(10) % 10, r2 = (unsigned)game_random(10) % 10;
            unsigned r3 = (unsigned)game_random(10) % 10;
            snprintf(g->combo[n], sizeof g->combo[n], "%u%u%u%u%u", b % 10 + (b >= 10 ? 0 : 0), f, r1, r2, r3);
            if (b >= 10) snprintf(g->combo[n], sizeof g->combo[n], "1%u%u%u%u", f, r1, r2, r3);
            g->combo_n++;
            char t[40];
            snprintf(t, sizeof t, "%s%s", exe_str(EXE_DS + 0x6DA3), g->combo[n]);   /* NOTE SHOWS: */
            ui_message(g, t, 7);
            g->ui.lmode = 4;                            /* the recorder opens with the note */
            game_add_note(g, 1);
        }
        return 0;
    }
    int px = (int)g->pl.x, py = (int)g->pl.y, slot = g->use_slot;
    char t[48];
    switch (code) {
    case 0x1B:                                          /* NEUTRON DETONATOR 0x0D9AE: robots within 3 cells */
        if (g->engaged >= 0 && g->robots[g->engaged].type == 8) return code;
        game_asound(g, 0x27);                           /* Amiga 0x1BE0A */
        snprintf(t, sizeof t, "%d%s", kill_robots_in(g, px - 3, py - 3, px + 3, py + 3), exe_str(EXE_DS + 0x70F8));
        ui_message(g, t, 7);
        return 0;
    case 0x1C:                                          /* RF FREEZER 0x0DAE6: robots stop (not in building 5) */
        if (g->fl.building == 5) return code;
        g->freeze = 1;
        game_asound(g, 0x1E);                           /* Amiga 0x1BF06 */
        return 0;
    case 0x1D: case 0x1E: {                             /* hemispheres 0x0DB0A: together the KRELLIAN SPHERE */
        int other = code == 0x1D ? 0x1E : 0x1D;
        for (int i = 0; i < 10; i++)
            if (g->inv[i] == other) { g->inv[i] = 0x1F; game_asound(g, 0x1F); return 0; }   /* Amiga 0x1BF7E */
        ui_message(g, exe_str(EXE_DS + (code == 0x1D ? 0x74AF : 0x74C7)), 0xD);
        return code;
    }
    case 0x1F:                                          /* KRELLIAN POWER SPHERE: USE? -> all robots gone */
        ui_message(g, exe_str(EXE_DS + 0x74DF), 7);
        g->ui.prompt = 10; g->pending_slot = slot;
        return code;
    case 0x20: {                                        /* BOLA BOMB 0x0DC68: robot in front -100 hp */
        static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
        int h = ui_heading(g), i = robot_at(g, px + dx[h], py + dy[h]);
        game_asound(g, 0x05);                           /* Amiga 0x1C0CA */
        if (i >= 0 && (g->robots[i].hp -= 100) <= 0) robot_destroyed(g, i);      /* Gar too */
        else { spawn_fx(g, px + dx[h] * 0.7f + 0.5f, py + dy[h] * 0.7f + 0.5f); game_sound(g, SND_BLAST); }   /* 0x05EE6 */
        return 0;
    }
    case 0x21:                                          /* PHOTON EMITTER (OFF) 0x0DDF2: switch on */
        if (slot == 53) { ui_message(g, exe_str(EXE_DS + 0x74F4), 0xD); return code; }
        if (g->ui.lmode == 1) game_plot(g, px, py, 1);
        game_asound(g, 0x15);                           /* Amiga 0x1C176 */
        return 0x22;
    case 0x22:                                          /* PHOTON EMITTER (ON): switch off */
        game_asound(g, 0x20);                           /* Amiga 0x1C1A2 */
        return 0x21;
    case 0x23:                                          /* ENERGY STORAGE DEVICE (EMPTY) 0x0DF5E */
        if (g->pl.energy < 0x42) { ui_message(g, exe_str(EXE_DS + 0x7526), 0xD); return code; }
        energy_use(g, 0x41);
        ui_message(g, exe_str(EXE_DS + 0x7509), 7);
        return 0x35;
    case 0x35:                                          /* ENERGY STORAGE DEVICE (FULL) 0x0E9EC */
        if (g->pl.energy >= 0x41) { ui_message(g, exe_str(EXE_DS + 0x7737), 0xD); return code; }
        energy_add(g, 0x3E);
        game_asound(g, 0x16);                           /* Amiga 0x1CB84 */
        ui_message(g, exe_str(EXE_DS + 0x771C), 7);
        return 0x23;
    case 0x24:                                          /* MAP 0x0E01A: the whole floor onto the plotter */
        if (g->ui.lmode != 1) { ui_message(g, exe_str(EXE_DS + 0x7542), 0xD); return code; }
        game_plot(g, 0x13, 10, 0x14);                   /* 0x0E01A: radius 20 = the whole floor (lit cells) */
        game_asound(g, 0x21);                           /* Amiga 0x1C216 */
        return 0;
    case 0x25:                                          /* STORAGE BOX 0x0C5DA: a random item */
        game_asound(g, 0x22); game_asound(g, -0x23);    /* Amiga 0x1C234 */
        return exe_u16(EXE_FAR + 0x36 + game_random(g->floor + 2) * 2);
    case 0x29:                                          /* LOCKED BOX 0x0E31A: needs the key */
        ui_message(g, exe_str(EXE_DS + (box_with(g, 0x2A) >= 0 ? 0x75FD : 0x7611)), 0xD);
        return code;
    case 0x2A:                                          /* KEY 0x0E34C: opens a locked box, the one on the floor first */
        if (((g->maze.cell[py][px] >> 4) & 0x7F) == 0x29) {
            g->maze.cell[py][px] = (uint16_t)((g->maze.cell[py][px] & ~0x7F0) | (exe_u16(EXE_FAR + 0x6E + game_random(g->fl.building * 3) * 2) & 0x7F) << 4);
            game_asound(g, 0x22); game_asound(g, -0x25);
            return 0;
        }
        for (int i = 0; i < 10; i++)
            if (g->inv[i] == 0x29) {
                g->inv[i] = exe_u16(EXE_FAR + 0x6E + game_random(g->fl.building * 3) * 2);
                game_asound(g, 0x22); game_asound(g, -0x25);    /* Amiga 0x1C430 */
                return 0;
            }
        ui_message(g, exe_str(EXE_DS + 0x7628), 0xD);     /* LOCKED BOX NEEDED */
        return code;
    case 0x26:                                          /* CIRCUIT ETCHER 0x0E09A: hint */
        for (int i = 0; i < 10; i++) if (g->inv[i] == 0x27) { ui_message(g, exe_str(EXE_DS + 0x7560), 0xD); return code; }
        ui_message(g, exe_str(EXE_DS + 0x7577), 0xD);
        return code;
    case 0x27: {                                        /* CIRCUIT ETCHER FUEL 0x0E0CC: makes a chip */
        int etcher = ((g->maze.cell[py][px] >> 4) & 0x7F) == 0x26;
        for (int i = 0; i < 10; i++) etcher |= g->inv[i] == 0x26;
        if (!etcher) { ui_message(g, exe_str(EXE_DS + 0x7591), 0xD); return code; }
        game_asound(g, 0x1F); game_asound(g, -0x17);    /* Amiga 0x1C2E4 */
        if (game_random(4) == 0) return 0x45 + game_random(g->fl.building + 1);
        return 0x4B + game_random(6);
    }
    case 0x28: {                                        /* UNIVERSAL REPAIR KIT 0x0E22A: needs a white crystal */
        int w = -1;
        for (int i = 0; i < 10 && w < 0; i++) if (g->inv[i] == 0x0F) w = i;
        if (w < 0) { ui_message(g, exe_str(EXE_DS + 0x75E1), 0xD); return code; }
        for (int i = 0; i < 13; i++) if (g->chip[i] == 2) g->chip[i] = 1;
        g->pl.damage = 0;
        g->pl.energy = GAUGE_MAX;
        g->inv[w] = 0x0B;                               /* the white crystal turns blue */
        game_asound(g, 0x24); game_asound(g, -0x17);    /* Amiga 0x1C366 */
        ui_message(g, exe_str(EXE_DS + 0x75CD), 7);
        return 0;
    }
    case 0x2B: {                                        /* STARBURST 0x0E3BC: robots along the 4 corridors */
        static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
        int n = 0;
        game_asound(g, 0x27);                           /* Amiga 0x1C4D0 */
        for (int d = 0; d < 4; d++)
            for (int k = 0; k < 40; k++) {
                int x = px + dx[d] * k, y = py + dy[d] * k;
                if (k && cell_type(g, x, y) != 2) break;
                int i = robot_at(g, x, y);
                if (i >= 0 && g->robots[i].type != 8) n += kill_robots_in(g, x, y, x, y);
            }
        snprintf(t, sizeof t, "%d%s", n, exe_str(EXE_DS + 0x70F8));
        ui_message(g, t, 7);
        return 0;
    }
    case 0x2E:                                          /* CIRCUIT REPAIR MODULE 0x0E78C */
        for (int i = 0; i < 13; i++) if (g->chip[i] == 2) g->chip[i] = 1;
        ui_message(g, exe_str(EXE_DS + 0x7676), 7);
        game_asound(g, 0x0A);                           /* Amiga 0x1C816 */
        return 0;
    case 0x2F: {                                        /* HAND GRENADE 0x0C3A4: robot or trap in front */
        static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
        /* robot in the cell ahead (not Gar), else a trap there, else a robot two cells ahead; then always the
         * explosion (0x0B670 for a robot, else 0x05EE6 in front: blast sound + the 4 BLAST frames) */
        int h = ui_heading(g), x1 = px + dx[h], y1 = py + dy[h], x2 = px + 2 * dx[h], y2 = py + 2 * dy[h], hit = 0;
        int i = robot_at(g, x1, y1);
        if (i >= 0) { if (g->robots[i].type != 8) hit = kill_robots_in(g, x1, y1, x1, y1); }
        else if (x1 >= 0 && y1 >= 0 && x1 < MAZE_W && y1 < MAZE_H &&
                 ((g->maze.cell[y1][x1] >> 4) & 0x7F) >= 0x3B && ((g->maze.cell[y1][x1] >> 4) & 0x7F) <= 0x40)
            g->maze.cell[y1][x1] &= (uint16_t)~0x7F0;
        else if ((i = robot_at(g, x2, y2)) >= 0 && g->robots[i].type != 8) hit = kill_robots_in(g, x2, y2, x2, y2);
        if (!hit) {
            float ex = cell_type(g, x1, y1) >= 2 ? x1 + 0.5f : g->pl.x + cosf(g->pl.a) * 0.7f;
            float ey = cell_type(g, x1, y1) >= 2 ? y1 + 0.5f : g->pl.y + sinf(g->pl.a) * 0.7f;
            spawn_fx(g, ex, ey);
            game_sound(g, SND_BLAST);
        }
        return 0;
    }
    case 0x30:                                          /* TOXIC WASTE 0x0E7FC: damage = slot, energy 4*slot+2 */
        game_random(40);
        game_asound(g, 0x16);                           /* Amiga 0x1C9F2 */
        hull_damage(g, slot);
        energy_add(g, slot * 4 + 2);
        return 0;
    case 0x31:                                          /* TRANSPORT BEACON AND ACTIVATOR 0x0E840 */
        if (slot == 53) { ui_message(g, exe_str(EXE_DS + 0x76E0), 0xD); return code; }
        ui_message(g, exe_str(EXE_DS + (g->fl.beacon_x ? 0x76AC : 0x76C9)), g->fl.beacon_x ? 0xD : 7);
        g->ui.prompt = 11; g->pending_slot = slot;
        return code;
    case 0x32:                                          /* TRANSPORT BEACON ACTIVATOR 0x0E9B4 */
        if (!g->fl.beacon_x) { ui_message(g, exe_str(EXE_DS + 0x76FD), 0xD); return code; }
        g->pl.x = g->fl.beacon_x + 0.5f; g->pl.y = g->fl.beacon_y + 0.5f;
        g->pl.a = (g->fl.beacon_dir - 2) * 1.5707963f;
        game_asound(g, 0x18);                           /* Amiga 0x1CAE4 */
        return code;
    }
    ui_message(g, item_name(code), 7);                  /* nothing happens */
    return code;
}

/* recorder note (0x09C58 / 0x09CE0): inserted at the current position; line 2 = "BLD:b FLR:f xx/yy" */
void game_add_note(Game *g, int kind)
{
    if (g->note_n >= 50) return;
    if (g->note_n == 0) { g->note_n = 1; g->note_cur = 0; }
    else {
        g->note_n++;
        for (int i = g->note_n - 1; i > g->note_cur; i--) memcpy(g->notes[i], g->notes[i - 1], sizeof g->notes[i]);
    }
    char *l1 = g->notes[g->note_cur][0], *l2 = g->notes[g->note_cur][1];
    int x = (int)g->pl.x, y = (int)g->pl.y;
    if (kind == 1 && g->combo_n > 0) {
        char c[8];
        memcpy(c, g->combo[g->combo_n - 1], sizeof c - 1);
        c[7] = 0;
        snprintf(l1, 33, "%s%s", exe_str(EXE_DS + 0x6DA3), c);
    }
    else if (kind == 2)
        snprintf(l1, 20, "%s", item_name((g->maze.cell[y][x] >> 4) & 0x7F));
    else
        snprintf(l1, 33, "%s", exe_str(EXE_DS + exe_u16(EXE_FAR + 0xEBE + (g->maze.cell[y][x] & 15) * 10)));
    snprintf(l2, 33, "%s%d%s%d%s%02d%s%02d", exe_str(EXE_DS + 0x6DB0), g->fl.building, exe_str(EXE_DS + 0x6DB5),
             g->fl.floor, exe_str(EXE_DS + 0x6DBB), x, exe_str(EXE_DS + 0x6DBF), y);
}

/* ---- save / load (the port's own file, see REVERSE.md) ---- */
#define SAVE_MAGIC 0x33504956u   /* "VIP3" */
#define SAVE_VER   4
int game_save(Game *g)
{
    if (!g->savepath[0]) return 0;
    store_robots(g);
    FILE *fp = fopen(g->savepath, "wb");
    if (!fp) return 0;
    uint32_t hdr[2] = { SAVE_MAGIC, SAVE_VER };
    int ok = fwrite(hdr, sizeof hdr, 1, fp) == 1;
    g->saved_maze[g->floor] = g->maze;
    g->saved_fl[g->floor] = g->fl;
    ok &= fwrite(&g->floor, sizeof g->floor, 1, fp) == 1;
    ok &= fwrite(g->saved_maze, sizeof g->saved_maze, 1, fp) == 1;
    ok &= fwrite(g->saved_fl, sizeof g->saved_fl, 1, fp) == 1;
    ok &= fwrite(g->visited, sizeof g->visited, 1, fp) == 1;
    ok &= fwrite(&g->pl, sizeof g->pl, 1, fp) == 1;
    ok &= fwrite(g->inv, sizeof g->inv, 1, fp) == 1;
    ok &= fwrite(g->chip, sizeof g->chip, 1, fp) == 1;
    int gear[3] = { g->weapon_level, g->shield_level, g->shield_on };
    ok &= fwrite(gear, sizeof gear, 1, fp) == 1;
    ok &= fwrite(g->combo, sizeof g->combo, 1, fp) == 1 && fwrite(&g->combo_n, sizeof g->combo_n, 1, fp) == 1;
    ok &= fwrite(g->storage_open, sizeof g->storage_open, 1, fp) == 1;
    ok &= fwrite(g->notes, sizeof g->notes, 1, fp) == 1;
    ok &= fwrite(&g->note_n, sizeof g->note_n, 1, fp) == 1 && fwrite(&g->note_cur, sizeof g->note_cur, 1, fp) == 1;
    ok &= fwrite(g->hdd, sizeof g->hdd, 1, fp) == 1 && fwrite(&g->gar_state, sizeof g->gar_state, 1, fp) == 1;
    ok &= fclose(fp) == 0;
    return ok;
}

int game_load(Game *g)
{
    if (!g->savepath[0]) return 0;
    FILE *fp = fopen(g->savepath, "rb");
    if (!fp) return 0;
    uint32_t hdr[2];
    int floor, gear[3];
    static Maze mz[NUM_FLOORS];
    static Floor fl[NUM_FLOORS];
    uint8_t vis[NUM_FLOORS];
    Player pl;
    int inv[10], chip[13];
    int ok = fread(hdr, sizeof hdr, 1, fp) == 1 && hdr[0] == SAVE_MAGIC && hdr[1] == SAVE_VER;
    ok = ok && fread(&floor, sizeof floor, 1, fp) == 1 && floor >= 0 && floor < NUM_FLOORS;
    ok = ok && fread(mz, sizeof mz, 1, fp) == 1 && fread(fl, sizeof fl, 1, fp) == 1;
    ok = ok && fread(vis, sizeof vis, 1, fp) == 1 && fread(&pl, sizeof pl, 1, fp) == 1;
    ok = ok && fread(inv, sizeof inv, 1, fp) == 1 && fread(chip, sizeof chip, 1, fp) == 1;
    ok = ok && fread(gear, sizeof gear, 1, fp) == 1;
    static char combo[51][7], notes[50][2][33];
    int combo_n = 0, note_n = 0, note_cur = 0;
    uint8_t sopen[NUM_FLOORS];
    ok = ok && fread(combo, sizeof combo, 1, fp) == 1 && fread(&combo_n, sizeof combo_n, 1, fp) == 1;
    ok = ok && fread(sopen, sizeof sopen, 1, fp) == 1 && fread(notes, sizeof notes, 1, fp) == 1;
    ok = ok && fread(&note_n, sizeof note_n, 1, fp) == 1 && fread(&note_cur, sizeof note_cur, 1, fp) == 1;
    int hdd[5], gar = 0;
    ok = ok && fread(hdd, sizeof hdd, 1, fp) == 1 && fread(&gar, sizeof gar, 1, fp) == 1;
    fclose(fp);
    if (!ok) return 0;
    memcpy(g->saved_maze, mz, sizeof mz);
    memcpy(g->saved_fl, fl, sizeof fl);
    memcpy(g->visited, vis, sizeof vis);
    memcpy(g->inv, inv, sizeof inv);
    memcpy(g->chip, chip, sizeof chip);
    g->weapon_level = gear[0]; g->shield_level = gear[1]; g->shield_on = gear[2];
    memcpy(g->combo, combo, sizeof combo); g->combo_n = combo_n;
    memcpy(g->storage_open, sopen, sizeof sopen);
    memcpy(g->notes, notes, sizeof notes); g->note_n = note_n; g->note_cur = note_cur;
    memcpy(g->hdd, hdd, sizeof hdd); g->gar_state = gar;
    g->floor = -1;                                    /* do not store the current floor over it */
    game_load_floor(g, floor);
    g->pl = pl;
    if (g->classic) snap_player(g);
    return 1;
}

/* robots back into the cells (bits 12-14 = slot+1), like the original keeps them in MAZE<n>.WK */
static void store_robots(Game *g)
{
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) g->maze.cell[y][x] &= (uint16_t)~0x7000;
    for (int i = 0; i < MAX_ROBOTS; i++) {
        Robot *r = &g->robots[i];
        if (!r->alive) continue;
        int x = r->cx, y = r->cy;
        if (x >= 0 && y >= 0 && x < MAZE_W && y < MAZE_H)
            g->maze.cell[y][x] = (uint16_t)((g->maze.cell[y][x] & ~0x7000) | ((r->slot + 1) & 7) << 12);
    }
}

void game_load_floor(Game *g, int floor)
{
    memset(g->door_amt, 0, sizeof g->door_amt);
    char p[640], name[64];
    if (floor < 0) floor = NUM_FLOORS - 1;
    if (floor >= NUM_FLOORS) floor = 0;

    /* change_floor 0x02FF8: keep the floor we leave (MAZE<n>.WK), then load or generate the next */
    if (g->floor >= 0 && g->floor < NUM_FLOORS) {
        store_robots(g);
        g->fl.start_x = (int)g->pl.x;             /* DS:0x9DA4/0xA08C/0xA2AC are saved with the floor */
        g->fl.start_y = (int)g->pl.y;
        g->fl.start_dir = ui_heading(g);
        g->saved_maze[g->floor] = g->maze;
        g->saved_fl[g->floor] = g->fl;
    }
    g->floor = floor;
    if (g->visited[floor]) {
        g->maze = g->saved_maze[floor];
        g->fl = g->saved_fl[floor];
    } else {
        snprintf(name, sizeof name, "MAZES/MAZE%d.SDW", floor);
        path(p, sizeof p, g, name);
        if (!maze_load(&g->maze, p)) { fprintf(stderr, "cannot load %s\n", p); return; }
        gen_floor(&g->maze, &g->fl, floor);
        if (floor == 0) gen_new_game_fixup(&g->maze);     /* new_game 0x02DC8 */
        g->visited[floor] = 1;
    }
    /* room pictures: room table 1775:0EB6 (types 4..15 = the 12 pictures of ROOMS.SDW in order) */
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            int t = g->maze.cell[y][x] & 15;
            g->maze.room_pic[y][x] = (uint8_t)(t >= 4 ? t - 4 : 0);
        }
    /* communication room text: MSGS\\MSG<n> = lines of [u16 length][chars] (0x00D6C, 25 x 20) */
    g->floor_msg_n = 0;
    snprintf(name, sizeof name, "MSGS/MSG%d", floor);
    path(p, sizeof p, g, name);
    FILE *mf = fopen(p, "rb");
    if (mf) {
        for (int i = 0; i < 25; i++) {
            int lo = fgetc(mf), hi = fgetc(mf);
            if (lo < 0 || hi < 0) break;
            int n = lo | hi << 8, k = 0;
            for (int j = 0; j < n; j++) {
                int ch = fgetc(mf);
                if (ch < 0) break;
                if (k < 20) g->floor_msg[i][k++] = (char)ch;
            }
            g->floor_msg[i][k] = 0;
            g->floor_msg_n = i + 1;
        }
        fclose(mf);
    }
    g->ui.view_mode = 0; g->ui.sel = -1;

    /* player: where it was last on this floor (new floor: the script's start = the turbolift),
     * heading 1 N, 2 E, 3 S, 4 W */
    g->pl.x = g->fl.start_x + 0.5f;
    g->pl.y = g->fl.start_y + 0.5f;
    g->pl.a = (g->fl.start_dir - 2) * 1.5707963f;

    /* robots from the cells (bits 12-14 = slot+1, slot -> robot type) */
    memset(g->robots, 0, sizeof g->robots);
    memset(g->fx, 0, sizeof g->fx);
    int n = 0;
    for (int y = 0; y < MAZE_H; y++)
        for (int x = 0; x < MAZE_W; x++) {
            int slot = ((g->maze.cell[y][x] >> 12) & 7) - 1;
            if (slot < 0 || n >= MAX_ROBOTS) continue;
            int type = g->fl.guard_types[slot];
            if (type < 0 || type >= 33) continue;
            Robot *r = &g->robots[n++];
            r->alive = 1;
            r->type = type;
            r->slot = slot;
            r->cx = x; r->cy = y;
            r->x = x + 0.5f; r->y = y + 0.5f;
            r->maxhp = r->hp = (float)(exe_u16(EXE_FAR + 0x112A + type * 32 + 4) & 0xFF);   /* table byte 4 */
            r->anim = (float)((x * 7 + y * 13) % 10) / 10.0f;
        }
    g->engaged = -1;
    /* f_0AE28: "SUB FLOOR n OF BUILDING m" (strings DS:0x6EB4 / DS:0x6EBF) */
    char msg[64];
    snprintf(msg, sizeof msg, "%s%d%s%d", exe_str(EXE_DS + 0x6EB4), g->fl.floor,
             exe_str(EXE_DS + 0x6EBF), g->fl.building);
    game_message(g, msg);
}

static int cell_type(const Game *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return 1;
    return g->maze.cell[y][x] & 15;
}

/* access card check 0x0B35A: a card of at least the door's colour in a holding box */
int game_has_card(const Game *g, int x, int y)
{
    int col = ((g->maze.cell[y][x] >> 4) & 0x7F) - 0x78;      /* 1 blue .. 5 white */
    if (col < 1 || col > 5) return 1;
    for (int i = 0; i < 10; i++)
        if (g->inv[i] >= col && g->inv[i] <= 5) return 1;
    return 0;
}

/* may the Viper be in cell (x,y), coming from cell (fx,fy)? (step rules of 0x08532: walls block,
 * doors need the card, rooms are only entered through their door) */
static int robot_at(const Game *g, int x, int y);
static int player_may_enter(Game *g, int x, int y, int fx, int fy, int *denied)
{
    int t = cell_type(g, x, y);
    if (t == 0 || t == 1) return 0;
    if (x == fx && y == fy) return 1;
    if (t == 3 && !game_has_card(g, x, y)) { *denied = 1; return 0; }
    if (t >= 4 && cell_type(g, fx, fy) != 3 && t != 5) return 0;   /* rooms only via the door */
    if (t == 5 && cell_type(g, fx, fy) != 3 && cell_type(g, fx, fy) != 5) return 0;
    return 1;
}

static int player_blocked(Game *g, float x, float y, float r, int *denied)
{
    int fx = (int)g->pl.x, fy = (int)g->pl.y;
    float px[4] = { x - r, x + r, x - r, x + r }, py[4] = { y - r, y - r, y + r, y + r };
    for (int k = 0; k < 4; k++)
        if (!player_may_enter(g, (int)px[k], (int)py[k], fx, fy, denied)) return 1;
    return !player_may_enter(g, (int)x, (int)y, fx, fy, denied);
}

/* 0x0813E / 0x081A4: a robot the Viper can see stands in the way and has to be fought. In the dark, and when the Viper
 * comes out of a door, it is pushed aside instead (push_robot) */
static int robot_blocks(const Game *g, int x, int y)
{
    return robot_at(g, x, y) >= 0 && game_is_lit(g, x, y) && cell_type(g, (int)g->pl.x, (int)g->pl.y) != 3;
}
static int robot_in_way(const Game *g, float x, float y)
{
    int cx = (int)x, cy = (int)y;
    return (cx != (int)g->pl.x || cy != (int)g->pl.y) && robot_blocks(g, cx, cy);
}

static void move_player(Game *g, float mx, float my)
{
    Player *pl = &g->pl;
    int denied = 0;
    float ox = pl->x, oy = pl->y;
    if (!player_blocked(g, pl->x + mx, pl->y, PL_RADIUS, &denied) && !robot_in_way(g, pl->x + mx, pl->y)) pl->x += mx;
    if (!player_blocked(g, pl->x, pl->y + my, PL_RADIUS, &denied) && !robot_in_way(g, pl->x, pl->y + my)) pl->y += my;
    if ((mx || my) && pl->x == ox && pl->y == oy && !denied) {   /* bump into a wall 0x0C024 (40 Hz) */
        if (!g->bumping) game_sound(g, SND_BUMP);
        g->bumping = 1;
    } else if (mx || my) g->bumping = 0;
    if (denied && g->denied_t <= 0) {                        /* ACCESS DENIED (0x6C66, colour 0xD) */
        ui_message(g, exe_str(EXE_DS + 0x6C66), 0xD);
        sound2(g, SND_BUMP, 0x11);                           /* Amiga 0x19DAA */
        g->denied_t = 1.5f;
    }
    /* energy per step (0x09F2C): every 11 steps 1 + shield + weapon px, and 1 px self repair */
    float d = sqrtf((pl->x - ox) * (pl->x - ox) + (pl->y - oy) * (pl->y - oy));
    g->step_acc += d;
    while (g->step_acc >= 1.0f) {
        g->step_acc -= 1.0f;
        if (++g->steps > 10) {
            int emitter = 0;
            for (int i = 0; i < 10; i++) emitter |= g->inv[i] == 0x22;     /* DS:0x8DC6 */
            energy_use(g, 1 + g->shield_on + emitter + g->ui.weapon_on);
            pl->damage -= 1;
            if (pl->damage < 0) pl->damage = 0;
            g->steps = 0;
        }
    }
}

int game_door_open(const Game *g, int x, int y)
{
    float dx = g->pl.x - (x + 0.5f), dy = g->pl.y - (y + 0.5f);
    if ((int)g->pl.x == x && (int)g->pl.y == y) return 1;
    return game_has_card(g, x, y) && dx * dx + dy * dy < 1.45f * 1.45f;
}

/* 0x0AA1C: plot the square of radius r around (cx, cy): lit cells (or with the photon emitter) get bit 15 */
void game_plot(Game *g, int cx, int cy, int r)
{
    for (int y = cy - r; y <= cy + r; y++)
        for (int x = cx - r; x <= cx + r; x++)
            if (x >= 0 && y >= 0 && x < MAZE_W && y < MAZE_H && game_is_lit(g, x, y)) g->maze.seen[y][x] = 1;
}

int game_is_lit(const Game *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return 1;
    if (!(g->maze.cell[y][x] & 0x800)) return 1;
    for (int i = 0; i < 10; i++)
        if (g->inv[i] == 0x22) return 1;                     /* PHOTON EMITTER (ON) */
    return 0;
}

/* the room's back-wall picture; Amiga style: its animation (frames 1..n-1 loop, ~6 per second) */
const Image *game_room_tex(const Game *g, int t)
{
    int k = t - 4;
    if (k < 0 || k >= 12) k = 0;
    if (t == 9 && g->store_tex.w > 0) return &g->store_tex;
    if (t == 10 && g->comp_tex.w > 0) return &g->comp_tex;
    if (g->style && g->room_ami_n[k] > 0) {
        const Ui *u = &g->ui;
        int d = t == 4 ? 0 : t == 5 ? 1 : -1;             /* shuttle / turbolift doors opening (0x1ED80) */
        if (d >= 0 && u->door_kind == d && g->door_ami_n[d] > 0) {
            int n = g->door_ami_n[d], f = u->door_dir > 0 ? (int)(u->door_t / 0.06f) : n - 1 - (int)(u->door_t / (0.25f / n));
            if (f > n - 1) f = n - 1;
            if (f >= 0) return &g->door_ami[d][f];
            return &g->room_ami[k][0];
        }
        int n = g->room_ami_n[k], f = n > 1 ? 1 + (int)(g->time * 6.0f) % (n - 1) : 0;
        return &g->room_ami[k][f];
    }
    return &g->room_tex[k];
}

int game_room_type(const Game *g)
{
    int t = cell_type(g, (int)g->pl.x, (int)g->pl.y);
    return t >= 4 ? t : 0;
}

/* f_04E58: rooms work when the Viper faces the back wall, i.e. the door is behind it */
static int facing_back_wall(const Game *g)
{
    static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
    int h = ui_heading(g), x = (int)g->pl.x - dx[h], y = (int)g->pl.y - dy[h];
    int t = cell_type(g, x, y);
    return t == 3 || t == 2;          /* (2: the arrival turbolift may open straight into a corridor) */
}

int game_store_here(const Game *g) { return game_room_type(g) == 9 && g->storage_open[g->floor] && facing_back_wall(g); }

static int box_with(const Game *g, int code)
{
    for (int i = 0; i < 10; i++) if (g->inv[i] == code) return i;
    return -1;
}

void game_change_floor(Game *g, int maze, const char *msg)
{
    game_load_floor(g, maze);
    if (msg) ui_message(g, msg, 7);
}

/* click on the back wall of a room (0x0F03C, by room type) */
void game_room_activate(Game *g)
{
    Ui *u = &g->ui;
    int t = game_room_type(g);
    if (!t) return;
    if (u->view_mode == 2) { u->view_mode = 0; return; }     /* Space ends the text, as in the original (0x0179E) */
    int lit = game_is_lit(g, (int)g->pl.x, (int)g->pl.y);
    switch (t) {
    case 4:                                                  /* shuttle 0x0F0C6 */
        if (!facing_back_wall(g)) break;
        ui_message(g, exe_str(EXE_DS + 0x7852), 7); u->prompt = 5;        /* USE SHUTTLE? */
        u->door_kind = 0; u->door_dir = 1; u->door_t = 0;                 /* the doors open (0x05490) */
        break;
    case 5:                                                  /* turbolift 0x0F1CE */
        if (!facing_back_wall(g)) break;
        ui_message(g, exe_str(EXE_DS + 0x78B2), 7); u->prompt = 4;        /* USE TURBOLIFT? */
        u->door_kind = 1; u->door_dir = 1; u->door_t = 0;
        break;
    case 6:                                                  /* power room 0x0F312 */
        if (!facing_back_wall(g)) break;
        if (box_with(g, 0x33) < 0) ui_message(g, exe_str(EXE_DS + 0x7917), 0xD);
        else { ui_message(g, exe_str(EXE_DS + 0x78EC), 7); u->prompt = 6; }
        break;
    case 7:                                                  /* repair room 0x0F42A */
        if (!facing_back_wall(g)) break;
        if (box_with(g, 0x2D) < 0) ui_message(g, exe_str(EXE_DS + 0x794D), 0xD);
        else { ui_message(g, exe_str(EXE_DS + 0x792C), 7); u->prompt = 7; }
        break;
    case 11:                                                 /* security room 0x0F9FC */
        if (box_with(g, 0x34) < 0) ui_message(g, exe_str(EXE_DS + 0x7A26), 0xD);
        else { ui_message(g, exe_str(EXE_DS + 0x7A0E), 7); u->prompt = 8; }
        break;
    case 12:                                                 /* communication room 0x0FA5E */
        if (g->chip[5] != 1) { ui_message(g, exe_str(EXE_DS + 0x7A45), 0xD); break; }
        if (!facing_back_wall(g) || !lit) break;
        u->text_n = 0;
        for (int i = 0; i < g->floor_msg_n && i < 32 && strcmp(g->floor_msg[i], "END"); i++)
            snprintf(u->text[u->text_n++], sizeof u->text[0], "%s", g->floor_msg[i]);
        ui_text_start(g, 0xB, 10);
        break;
    case 13: case 14: case 15:                               /* vacant 0x0FB22.. */
        ui_message(g, exe_str(EXE_DS + 0x7A62), 7);
        break;
    case 9:                                                  /* storage room 0x0F692 */
        if (!g->storage_open[g->floor]) { u->view_mode = 3; u->keypad[0] = 0; }   /* keypad 0x055B6, from any side and in the dark */
        else if (facing_back_wall(g)) u->view_mode = 4;                            /* the 6 cubicles */
        break;
    case 8:                                                  /* terminal room 0x0F4F6: text by DS:0xA662 */
        if (!facing_back_wall(g) || !lit) break;
        if (g->gar_state == 2) { ui_message(g, exe_str(EXE_DS + 0x796A), 0xB); break; }   /* DATA LOADED BUT GAR IS ALIVE */
        if (g->gar_state > 3) { ui_message(g, exe_str(EXE_DS + 0x7987), 0xB); break; }
        {
            static const int tables[4] = { 0x1FB8, 0x1FE8, 0, 0x2010 };
            long t = EXE_DS + tables[g->gar_state];
            u->text_n = 0;
            for (int k = 0; k < 32; k++) {
                const char *line = exe_str(EXE_DS + exe_u16(t + 2 * k));
                if (!strcmp(line, "END")) break;
                snprintf(u->text[u->text_n++], sizeof u->text[0], "%s", line);
            }
            ui_text_start(g, 0xF, 9);
            if (g->gar_state == 3) g->end_state = 3;         /* DAT_9AC4 = 3: the end sequence follows */
        }
        break;
    case 10:                                                 /* computer room 0x0F992 */
        if (g->gar_state == 1) {
            if (g->chip[6] != 1) { ui_message(g, exe_str(EXE_DS + 0x79E0), 0xD); break; }   /* INTERFACE NEEDED */
            ui_message(g, exe_str(EXE_DS + 0x79C8), 7); u->prompt = 9;                       /* USE COMPUTER INTERFACE? */
        } else if (g->gar_state >= 2) ui_message(g, exe_str(EXE_DS + 0x79FA), 0xD);         /* DATA ALREADY LOADED */
        break;
    default:
        ui_message(g, u->hs[16].name, 7);
        break;
    }
}

void game_room_yes(Game *g, int prompt)
{
    Ui *u = &g->ui;
    switch (prompt) {
    case 4:                                                  /* turbolift: floor buttons */
        u->view_mode = 1;
        u->lift_sel = g->fl.floor - 1;
        break;
    case 5:                                                  /* shuttle: floor 1 <-> previous building's 5 */
        if (g->fl.floor == 1 && g->fl.building != 1)
        { snd_effect(SND_SHUTTLE); game_asound(g, 0x0C); game_asound(g, -0x0E);    /* Amiga 0x1F118 */
          game_change_floor(g, g->floor - 1, exe_str(EXE_DS + 0x785F)); }
        else if (g->fl.floor == 5 && g->fl.building != 5)
        { snd_effect(SND_SHUTTLE); game_asound(g, 0x0C); game_asound(g, -0x0E);
          game_change_floor(g, g->floor + 1, exe_str(EXE_DS + 0x787E)); }
        else ui_message(g, exe_str(EXE_DS + 0x789D), 7);    /* SHUTTLE OUT OF ORDER */
        break;
    case 6:                                                  /* power room: energy to the maximum */
        g->pl.energy = GAUGE_MAX;
        game_asound(g, 0x15); game_asound(g, -0x16);    /* Amiga 0x1F4C6 */
        ui_message(g, exe_str(EXE_DS + 0x78FF), 7);
        break;
    case 7:                                                  /* repair room: all damage repaired */
        g->pl.damage = 0;
        game_asound(g, 0x29); game_asound(g, -0x19);    /* Amiga 0x1F3A4 shut down, 0x1F5DA repaired */
        ui_message(g, exe_str(EXE_DS + 0x793D), 7);
        break;
    case 10:                                                 /* KRELLIAN SPHERE 0x0C8E2(.., 1) */
    case 8 + 100: {
        int n = 0;
        for (int i = 0; i < MAX_ROBOTS; i++)
            if (g->robots[i].alive && g->robots[i].type != 8) { g->robots[i].alive = 0; n++; }
        if (n && g->pending_slot >= 17 && g->pending_slot < 27) g->inv[g->pending_slot - 17] = 0;        /* 0x0C8E2: kept when nobody is there */
        if (n && g->pending_slot == 53) g->maze.cell[(int)g->pl.y][(int)g->pl.x] &= (uint16_t)~0x7F0;
        g->fl.robots_left -= n;
        if (g->fl.robots_left < 0) g->fl.robots_left = 0;
        g->engaged = -1;
        char t[40];
        snprintf(t, sizeof t, "%d%s", n, exe_str(EXE_DS + 0x70F8));
        ui_message(g, n ? t : exe_str(EXE_DS + 0x7125), n ? 7 : 0xD);
        if (n) { g->ui.flash_t = 0.2f; g->ui.flash_col = 0xD; sound2(g, SND_BLAST, 0x27); }   /* 0x0C8A2, Amiga 0x1BFE2 */
        break;
    }
    case 11: {                                               /* beacon set 0x0E840 */
        int px = (int)g->pl.x, py = (int)g->pl.y;
        if (g->fl.beacon_x && ((g->maze.cell[g->fl.beacon_y][g->fl.beacon_x] >> 4) & 0x7F) == 0x41)
            g->maze.cell[g->fl.beacon_y][g->fl.beacon_x] &= (uint16_t)~0x7F0;
        if (!((g->maze.cell[py][px] >> 4) & 0x7F)) g->maze.cell[py][px] |= 0x41 << 4;
        if (g->pending_slot >= 17 && g->pending_slot < 27) g->inv[g->pending_slot - 17] = 0x32;
        g->fl.beacon_x = px; g->fl.beacon_y = py; g->fl.beacon_dir = ui_heading(g);
        game_asound(g, 0x1C); game_asound(g, -0x17);    /* Amiga 0x1CA90 */
        ui_message(g, exe_str(EXE_DS + 0x76D5), 7);
        break;
    }
    case 9:                                                  /* computer interface 0x0FB6A (last floor only) */
        if (g->floor != 24) break;
        {
            int full = 0;
            for (int i = 0; i < 5; i++) {
                if (g->hdd[i] == 5) { full++; continue; }
                char t[48];
                snprintf(t, sizeof t, "MISSING %d DISK(S) FROM BLDG %d", 5 - g->hdd[i], i + 1);
                if (!g->ui.later_n && g->ui.later_t <= 0) { ui_message(g, t, 7); g->ui.later_t = 2.2f; }
                else if (g->ui.later_n < 5) snprintf(g->ui.later[g->ui.later_n++], sizeof g->ui.later[0], "%.31s", t);
            }
            if (full == 5) {
                g->gar_state += 2; ui_message(g, exe_str(EXE_DS + 0x1312), 7);                   /* UPLOADING SYSTEM */
                game_asound(g, 0x14);                                                             /* Amiga 0x1F408 */
            }
        }
        break;
    case 8: {                                                /* security room: all intruders gone */
        int b = box_with(g, 0x34), n = 0;
        for (int i = 0; i < MAX_ROBOTS; i++)
            if (g->robots[i].alive && g->robots[i].type != 8) { g->robots[i].alive = 0; n++; }
        if (n && b >= 0) g->inv[b] = 0;                      /* one time use, kept when nobody is there (0x0C8E2) */
        g->fl.robots_left -= n;
        if (g->fl.robots_left < 0) g->fl.robots_left = 0;
        g->engaged = -1;
        char t[40];
        game_asound(g, 0x27);                                /* (Amiga: the security room's blast) */
        snprintf(t, sizeof t, "%d%s", n, exe_str(EXE_DS + 0x710E));   /* n INTRUDERS DEACTIVATED */
        ui_message(g, n ? t : exe_str(EXE_DS + 0x7125), 7);
        break;
    }
    }
}

/* line of sight on the grid (DDA through cell centres) */
static int los(const Game *g, float x0, float y0, float x1, float y1)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    int steps = (int)(len * 8) + 1;
    for (int i = 1; i < steps; i++) {
        float t = (float)i / steps;
        if (maze_solid(&g->maze, (int)(x0 + dx * t), (int)(y0 + dy * t))) return 0;
    }
    return 1;
}

static void spawn_fx(Game *g, float x, float y)
{
    for (int i = 0; i < MAX_FX; i++)
        if (!g->fx[i].on) { g->fx[i] = (Effect){ 1, x, y, 0 }; return; }
}

/* ---- robots and combat (REVERSE.md › Combat) ---- */
#define T_ROBOT (EXE_FAR + 0x112A)       /* 32 bytes per robot type */
static int rbyte(int type, int off) { return exe_u16(T_ROBOT + type * 32 + off) & 0xFF; }
static int weapon_word(int level, int w) { return (int16_t)exe_u16(EXE_FAR + 0x86 + level * 6 + w * 2); }
static int shield_word(int level, int w) { return (int16_t)exe_u16(EXE_FAR + 0xA8 + level * 8 + w * 2); }

/* energy use 0x0B6FA: warnings below 14 (the shield switches off), the end at 0 */
static void energy_use(Game *g, int n)
{
    if (n < 1) n = 1;
    g->pl.energy -= n;
    if (g->pl.energy < 1) {
        g->pl.energy = 0;
        ui_message(g, exe_str(EXE_DS + 0x6EE5), 0xD);     /* ENERGY LEVEL AT ZERO */
        return;
    }
    if (g->pl.energy < 14) {
        ui_message(g, exe_str(EXE_DS + 0x6EFA), 0xD);     /* ENERGY LEVEL DANGEROUSLY LOW */
        if (g->shield_on) g->shield_on = 0;
    }
}

void game_sound(Game *g, int id)
{
    g->snd_req |= 1 << id;
    snd_effect(id);
}

/* Amiga style (VX2 sound calls, REVERSE.md › Amiga version): effects the DOS version does not have */
void game_asound(Game *g, int id) { (void)g; snd_amiga(id); }

/* one event, DOS effect or (Amiga style) the Amiga's own effect instead */
static void sound2(Game *g, int dos, int ami)
{
    if (snd_amiga_style()) { if (dos >= 0) g->snd_req |= 1 << dos; snd_amiga(ami); }
    else if (dos >= 0) game_sound(g, dos);
}

static void energy_add(Game *g, int n)                  /* 0x0B7B0 */
{
    snd_energy((int)g->pl.energy, n);
    g->pl.energy += n;
    if (g->pl.energy > GAUGE_MAX) g->pl.energy = GAUGE_MAX;
}

/* robots destroyed by bombs etc. (Gar excepted): count */
/* 0x0B670: explosion sound + BLAST frames; Gar's end is the first half of the mission */
static void robot_destroyed(Game *g, int i)
{
    Robot *r = &g->robots[i];
    r->alive = 0;
    spawn_fx(g, r->x, r->y);
    game_sound(g, SND_BLAST);
    if (r->type == 8) g->gar_state++;
    if (--g->fl.robots_left < 0) g->fl.robots_left = 0;
    if (g->engaged == i) g->engaged = -1;
}
static int kill_robots_in(Game *g, int x0, int y0, int x1, int y1)
{
    int n = 0;
    for (int i = 0; i < MAX_ROBOTS; i++) {
        Robot *r = &g->robots[i];
        if (!r->alive || r->type == 8 || r->cx < x0 || r->cx > x1 || r->cy < y0 || r->cy > y1) continue;
        r->alive = 0;
        spawn_fx(g, r->x, r->y);
        game_sound(g, SND_BLAST);
        if (g->engaged == i) g->engaged = -1;
        g->fl.robots_left--;
        n++;
    }
    if (g->fl.robots_left < 0) g->fl.robots_left = 0;
    return n;
}

/* the Viper steps onto a robot's cell (0x0868C): the robot moves to the first free corridor cell at
 * distance k = 1, 2, ... in the order x+k, y+k, x-k, y-k (walls in between do not matter). The original
 * keeps searching the other directions of the same k and writes the robot into every free one (a
 * duplication bug); the port moves it once. */
static void push_robot(Game *g, int ri, int x, int y)
{
    Robot *r = &g->robots[ri];
    for (int k = 1; k < 40; k++) {
        const int tx[4] = { x + k, x, x - k, x }, ty[4] = { y, y + k, y, y - k };
        for (int d = 0; d < 4; d++)
            if (cell_type(g, tx[d], ty[d]) == 2 && robot_at(g, tx[d], ty[d]) < 0) {
                r->cx = tx[d]; r->cy = ty[d];
                if (g->engaged == ri) g->engaged = -1;
                return;
            }
    }
}

/* traps 0x0D05E: content 0x3B..0x40 of the cell the Viper steps on; a working chip protects */
static void trap(Game *g, int code)
{
    int px = (int)g->pl.x, py = (int)g->pl.y;
    static const int guard_chip[6] = { 0, 1, 2, 3, 4, 7 };
    int k = code - 0x3B;
    if (g->chip[guard_chip[k]] == 1) {                    /* NO DAMAGE SUSTAINED, trap used up */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;
        ui_message(g, exe_str(EXE_DS + 0x77A4), 7);
        return;
    }
    switch (code) {
    case 0x3B:          /* gyroscope trap 0x0EBE8: spins 3..9 quarter turns to the right, then slides backward */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;     /* until the cell behind is no free corridor, energy -2 */
        g->pl.x = px + 0.5f; g->pl.y = py + 0.5f;
        g->pl.a = (ui_heading(g) - 2) * 1.5707963f;   /* square to the grid like the original's headings */
        g->gyro_turns = game_random(7) + 3;
        g->gyro_phase = 1; g->gyro_t = 0;
        game_asound(g, 0x32);                             /* Amiga 0x21746: loops while it spins */
        break;
    case 0x3C:                                            /* teleport trap: somewhere on the floor */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;
        for (;;) {
            int y = game_random(21), x = game_random(39);
            if (cell_type(g, x, y) == 2) { g->pl.x = x + 0.5f; g->pl.y = y + 0.5f; break; }
        }
        game_asound(g, 0x18);                             /* Amiga 0x21886 */
        energy_use(g, 2);
        break;
    case 0x3D:                                            /* proximity mine */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;
        g->ui.flash_t = 0.15f; g->ui.flash_col = 0xD;
        game_sound(g, SND_BLAST);
        hull_damage(g, game_random(10) + 2);
        break;
    case 0x3E:                                            /* de-plotter: plotter module damaged, map erased */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;
        if (g->chip[9] == 1) g->chip[9] = 2;
        game_asound(g, 0x01);                             /* Amiga 0x21982 */
        memset(g->maze.seen, 0, sizeof g->maze.seen);
        if (g->ui.lmode == 1) g->ui.lmode = 0;
        break;
    case 0x3F: {                       /* proton mine 0x0EE96: explosion sound, a random working chip damaged */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;
        game_sound(g, SND_BLAST);
        for (int tries = 0; tries < 13; tries++) {
            int i = game_random(13);
            if (g->chip[i] != 1) continue;
            g->chip[i] = 2;
            if (i == 8) g->shield_on = 0;                 /* 0x0C210: shield element, plotter module */
            if (i == 9 && g->ui.lmode == 1) g->ui.lmode = 0;
            char t[48];                                   /* chip names 1775:06D0 + 10i + 8 */
            snprintf(t, sizeof t, "%s DAMAGED", exe_str(EXE_DS + exe_u16(EXE_FAR + 0x6D0 + i * 10 + 8)));
            ui_message(g, t, 7);
            energy_use(g, game_random(5) + 3);
            hull_damage(g, game_random(10) + 2);
            return;
        }
        ui_message(g, exe_str(EXE_DS + 0x77FD), 7);
        break;
    }
    case 0x40:                                            /* disruptor */
        g->maze.cell[py][px] &= (uint16_t)~0x7F0;
        g->ui.flash_t = 0.15f; g->ui.flash_col = 7;
        game_sound(g, SND_BLAST);
        energy_use(g, game_random(20) + 4);
        break;
    }
}

/* hull damage 0x0BA32 (at least 1) */
void game_energy_use(Game *g, int n) { energy_use(g, n); }
static void hull_damage(Game *g, int n)
{
    if (n < 1) n = 1;
    g->pl.damage += n;
    if (g->pl.damage >= GAUGE_MAX) { g->pl.damage = GAUGE_MAX; ui_message(g, exe_str(EXE_DS + 0x6F3D), 0xD); }
    else if (g->pl.damage > 118) ui_message(g, exe_str(EXE_DS + 0x6F4F), 0xD);   /* DAMAGE IS DANGEROUSLY HIGH */
}

static int robot_at(const Game *g, int x, int y)
{
    for (int i = 0; i < MAX_ROBOTS; i++)
        if (g->robots[i].alive && g->robots[i].cx == x && g->robots[i].cy == y) return i;
    return -1;
}

/* pursuit 0x0AEFC: robots within 5 cells step one cell toward the Viper (x first, then y) onto free
 * corridor cells, never onto the Viper's cell */
static void robots_pursue(Game *g)
{
    int px = (int)g->pl.x, py = (int)g->pl.y;
    int x0 = px - 5 < 0 ? 0 : px - 5, y0 = py - 5 < 0 ? 0 : py - 5;
    int x1 = px + 6 > MAZE_W ? MAZE_W : px + 6, y1 = py + 6 > MAZE_H ? MAZE_H : py + 6;
    uint8_t moved[MAX_ROBOTS] = { 0 };
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            int i = robot_at(g, x, y);
            if (i < 0 || moved[i]) continue;
            int nx = x, ny = y;
            if (x < px && cell_type(g, x + 1, y) == 2 && robot_at(g, x + 1, y) < 0) nx = x + 1;
            else if (x > px && cell_type(g, x - 1, y) == 2 && robot_at(g, x - 1, y) < 0) nx = x - 1;
            else if (y < py && cell_type(g, x, y + 1) == 2 && robot_at(g, x, y + 1) < 0) ny = y + 1;
            else if (y > py && cell_type(g, x, y - 1) == 2 && robot_at(g, x, y - 1) < 0) ny = y - 1;
            if ((nx == x && ny == y) || (nx == px && ny == py)) continue;
            g->robots[i].cx = nx; g->robots[i].cy = ny;
            g->robots[i].awake = 1;
            moved[i] = 1;
        }
}

/* encounter 0x04A4E: a robot in a neighbour cell (facing direction first) becomes the opponent */
static void check_engage(Game *g)
{
    static const int order[5][4] = { { 0 }, { 1, 3, 4, 2 }, { 2, 4, 3, 1 }, { 3, 1, 2, 4 }, { 4, 2, 1, 3 } };
    static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
    int h = ui_heading(g), px = (int)g->pl.x, py = (int)g->pl.y;
    for (int k = 0; k < 4; k++) {
        int d = order[h][k], i = robot_at(g, px + dx[d], py + dy[d]);
        if (i >= 0) { g->engaged = i; return; }
    }
    g->engaged = -1;
}

/* robot attack 0x04D26 / 0x0B57E: shield strength takes (random(attack+1)+1) / shield divisor first */
static void robot_attack(Game *g)
{
    if (g->engaged < 0) return;
    Robot *r = &g->robots[g->engaged];
    int atk = rbyte(r->type, 0), div = shield_word(g->shield_level, 3);
    if (div < 1) div = 1;
    int left = g->pl.shield - (game_random(atk + 1) + 1) / div;
    r->flash = 0.12f;
    if (left < 1) { g->pl.shield = 0; hull_damage(g, -left); }
    else g->pl.shield = left;
}

/* robot attack animation 0x06222 when the Viper faces the engaged robot: x pattern (table byte 3), then
 * the near frames by table byte 1, each shown 3 ticks, the laser sound, frame 0 and the attack itself.
 * The sequence stops when the engagement ends or the Viper turns away. Codes: 0..2 frame, 8 sound, 9 attack. */
static const signed char atk_seqs[3][20] = {
    { 0, 1, 2, 8, 1, 0, 9, -1 },
    { 0, 1, 2, 8, 0, 9, -1 },
    { 0, 1, 2, 1, 2, 8, 1, 2, 0, 9, -1 },
};
static int facing_engaged(const Game *g)
{
    if (g->engaged < 0) return 0;
    const Robot *r = &g->robots[g->engaged];
    static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
    int h = ui_heading(g);
    return r->cx == (int)g->pl.x + dx[h] && r->cy == (int)g->pl.y + dy[h];
}
/* the robot's attack sound; Amiga style: one per robot type (VX2 0x1DE2C, table 0x23E54) */
static void robot_sound(Game *g)
{
    int t = g->engaged >= 0 ? g->robots[g->engaged].type : 0;
    sound2(g, SND_LASER, g->ami_robot_fx[t >= 0 && t < 33 ? t : 0]);
}
static void attack_start(Game *g)
{
    Robot *r = &g->robots[g->engaged];
    int mv = rbyte(r->type, 3), pat = rbyte(r->type, 1);
    if (mv == 2) r->sway = game_random(5) * 8 - 16;           /* 216 + 8*random(5) */
    else if (mv == 4) {                                       /* 216..248 back and forth */
        if (!g->sway_dir) g->sway_dir = 8;
        if (r->sway + 232 > 0xF8) g->sway_dir = -8;
        if (r->sway + 232 < 0xD8) g->sway_dir = 8;
        r->sway += g->sway_dir;
    } else r->sway = 0;                                       /* 1/3: fixed 232 */
    if (pat > 2) { attack_now: robot_sound(g); robot_attack(g); return; }
    if (!facing_engaged(g)) goto attack_now;                  /* 0x04D26: not in view = sound + attack */
    g->atk_pat = pat + 1; g->atk_pos = 0; g->atk_wait = 0;
}
static void attack_step(Game *g)
{
    if (g->engaged < 0 || !facing_engaged(g)) {               /* the original checks before every step */
        if (g->engaged >= 0) g->robots[g->engaged].frame = 0;
        g->atk_pat = 0;
        return;
    }
    if (g->atk_wait > 0) { g->atk_wait--; return; }
    Robot *r = &g->robots[g->engaged];
    int c = atk_seqs[g->atk_pat - 1][g->atk_pos++];
    if (c >= 0 && c <= 2) { r->frame = c; if (c || atk_seqs[g->atk_pat - 1][g->atk_pos] != 9) g->atk_wait = 2; }
    else if (c == 8) robot_sound(g);
    else { r->frame = 0; g->atk_pat = 0; if (c == 9) robot_attack(g); }
}

/* 18.2 Hz timer (ISR 0x026D8) and its jobs in the main loop (0x0A86C) */
static void timer_tick(Game *g)
{
    if (++g->c_cool > weapon_word(g->weapon_level, 2)) { g->c_cool = 1; g->cool_n++; }
    if (g->shield_on && ++g->c_shield > shield_word(g->shield_level, 1)) {
        g->c_shield = 1;
        if (g->pl.shield < 31) {                             /* recharge 0x0BC30, energy every n steps */
            g->pl.shield++;
            if (++g->recharge_cost > shield_word(g->shield_level, 2)) { g->recharge_cost = 1; energy_use(g, 1); }
        }
    }
    if (g->atk_pat) attack_step(g);
    else if (g->engaged >= 0) {
        if (++g->c_attack > 20) { g->c_attack = 0; if (!g->freeze) attack_start(g); }
    } else g->c_attack = 0;
    if (++g->c_pursuit > 45) {
        g->c_pursuit = 0;
        if (!g->freeze) robots_pursue(g);
        else if (++g->freeze > 5) g->freeze = 0;
    }
    if (g->cool_n) {                                         /* weapon cooling 0x0BAE6 */
        g->pl.weapon_temp -= g->cool_n;
        if (g->pl.weapon_temp < 0) g->pl.weapon_temp = 0;
        g->cool_n = 0;
    }
}

/* fire 0x08DE8: the robot picture under the crosshair (the original only lets the robot in front
 * be hit; the 3D view allows it up to 3 cells away). Body rect: weapon power, hot spot rect: plus
 * power ^ table byte 7. Rects (table bytes 8.. and 20..) are relative to the 32x34 near frame. */
static void fire(Game *g, const Input *in)
{
    Player *pl = &g->pl;
    if (pl->weapon_temp > 25) { ui_message(g, exe_str(EXE_DS + 0x6CAC), 0xD); return; }   /* WEAPON MALFUNCTION */
    pl->weapon_temp += 4;                                    /* 0x0BB48 */
    if (pl->weapon_temp > 31) pl->weapon_temp = 31;
    g->ui.shot_t = 0.12f;
    game_sound(g, SND_SHOT);                                 /* shot_anim 0x0B5E8 */
    g->ui.shot_x = in->aim_set ? in->aim_x : 0;
    g->ui.shot_y = in->aim_set ? in->aim_y : 0;
    float ax = (g->ui.shot_x + 1) * 0.5f * VIEW_W * UI_SCALE, ay = (g->ui.shot_y + 1) * 0.5f * VIEW_H * UI_SCALE;
    int best = -1, bf = 0;
    float bd = 1e9f, lx = 0, ly = 0;
    for (int i = 0; i < g->spr_n; i++) {
        if (ax < g->spr[i].x0 || ax >= g->spr[i].x1) continue;
        if (!in->aim_free_y && (ay < g->spr[i].y0 || ay >= g->spr[i].y1)) continue;
        Robot *r = &g->robots[g->spr[i].robot];
        if (!r->alive || g->spr[i].depth >= bd || g->spr[i].depth > 6.0f) continue;   /* pursuit range */
        if (!los(g, pl->x, pl->y, r->x, r->y)) continue;
        float cx = g->spr[i].fx + (ax - g->spr[i].x0) / (g->spr[i].x1 - g->spr[i].x0) * g->spr[i].fw;
        float cy = g->spr[i].fy + (ay - g->spr[i].y0) / (g->spr[i].y1 - g->spr[i].y0) * g->spr[i].fh;
        if (in->aim_free_y) {                 /* centre fire: the body (or else hot spot) rect in this column */
            cy = g->spr[i].fy + g->spr[i].fh * 0.5f;
            if (g->spr[i].frame >= 2) {
                int k = g->spr[i].frame - 2, t = r->type, px = (int)cx - (24 + 32 * k);
                /* the hot spot where the column passes it, else the body. Up to 1.1.3 the body came first: 5 points
                 * a shot against 125 and more, nobody could get past floor 4 with the trigger alone */
                if (px >= rbyte(t, 8 + 4 * k) && px <= rbyte(t, 10 + 4 * k) && rbyte(t, 10 + 4 * k))
                    cy = (rbyte(t, 9 + 4 * k) + rbyte(t, 11 + 4 * k)) * 0.5f;
                else if (px >= rbyte(t, 20 + 4 * k) && px <= rbyte(t, 22 + 4 * k) && rbyte(t, 22 + 4 * k))
                    cy = (rbyte(t, 21 + 4 * k) + rbyte(t, 23 + 4 * k)) * 0.5f;
                else continue;                    /* the column passes through a gap in the robot */
            }
        }
        bd = g->spr[i].depth; best = g->spr[i].robot; bf = g->spr[i].frame;
        g->spr_hit_h = g->spr[i].y1 - g->spr[i].y0;
        lx = cx; ly = cy;
    }
    energy_use(g, 1);
    if (best < 0) return;
    Robot *r = &g->robots[best];
    int k = bf >= 2 ? bf - 2 : 0, power = weapon_word(g->weapon_level, 1);
    int fx0 = 24 + 32 * k;                                   /* near frame k starts at sheet x 24 + 32k */
    int px = (int)lx - (bf >= 2 ? fx0 : 0), py = (int)ly;
    int hb = 8 + 4 * k, bb = 20 + 4 * k, t = r->type;
    int hot = bf >= 2 && px >= rbyte(t, hb) && px <= rbyte(t, hb + 2) && py >= rbyte(t, hb + 1) && py <= rbyte(t, hb + 3);
    int body = bf < 2 || (px >= rbyte(t, bb) && px <= rbyte(t, bb + 2) && py >= rbyte(t, bb + 1) && py <= rbyte(t, bb + 3));
    if (!hot && !body) return;
    int dmg = power;
    if (hot) { int b = 1; for (int e = 0; e < rbyte(t, 7); e++) b *= power; dmg += b; }   /* 0x0921A */
    r->hp -= dmg;
    r->flash = 0.08f;
    r->awake = 1;
    /* explosion 0x05EAC: BLAST slice 1 (body) or 2 (hot spot) at the hit point */
    g->ui.blast_t = 0.18f;
    g->ui.blast_kind = hot ? 2 : 1;
    g->ui.blast_scale = (float)(g->spr_hit_h) / (34.0f * UI_SCALE);
    if (r->hp <= 0) {                                        /* destroyed 0x0B670 */
        robot_destroyed(g, best);
    }
}

/* ------------------------------------------------------------------ classic view (port 1.1) */
static void snap_player(Game *g)
{
    Player *pl = &g->pl;
    pl->x = (int)pl->x + 0.5f; pl->y = (int)pl->y + 0.5f;
    float q = pl->a / 1.5707963f;
    pl->a = (float)(int)(q >= 0 ? q + 0.5f : q - 0.5f) * 1.5707963f;
}

void game_set_classic(Game *g, int on)
{
    g->classic = on != 0;
    g->cl_act = 0; g->cl_rep = 0; g->cl_mouse = 0;
    if (g->classic) snap_player(g);
}

/* the original's movement (arrows 0x0813E / 0x08176): one cell forward or back, a quarter turn left or
 * right; held keys, stick or screen arrows repeat. Sticks: up/down walk, left/right turn (no strafing). */
static void classic_move(Game *g, const Input *in, float move, float turn_rate, float dt)
{
    Player *pl = &g->pl;
    int act = 0;
    float side = turn_rate != 0 ? turn_rate : in->strafe;
    g->cl_mouse += in->turn;                             /* mouse drag: a quarter turn per ~0.6 rad */
    if (g->cl_mouse > 0.6f) { act = 4; g->cl_mouse = 0; }
    else if (g->cl_mouse < -0.6f) { act = 3; g->cl_mouse = 0; }
    else if (move > 0.5f) act = 1;
    else if (move < -0.5f) act = 2;
    else if (side < -0.5f) act = 3;
    else if (side > 0.5f) act = 4;
    if (!act) { g->cl_act = 0; g->cl_rep = 0; return; }
    if (act == g->cl_act && in->turn == 0) {             /* held: repeat */
        g->cl_rep -= dt;
        if (g->cl_rep > 0) return;
    }
    g->cl_act = act;
    g->cl_rep = act <= 2 ? 0.24f : 0.28f;
    snap_player(g);
    if (g->ui.view_mode) g->ui.view_mode = 0;            /* leave a room panel */
    if (act >= 3) { pl->a += act == 4 ? 1.5707963f : -1.5707963f; return; }
    static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
    int h = ui_heading(g), sx = act == 1 ? dx[h] : -dx[h], sy = act == 1 ? dy[h] : -dy[h];
    if (robot_blocks(g, (int)pl->x + sx, (int)pl->y + sy)) {         /* a robot blocks the cell */
        if (!g->bumping) game_sound(g, SND_BUMP);
        g->bumping = 1;
        return;
    }
    float ox = pl->x, oy = pl->y;
    move_player(g, (float)sx, (float)sy);
    if (pl->x != ox || pl->y != oy) { g->hall_page ^= 1; g->bumping = 0; }
    else g->bumping = 0;                                 /* every blocked step bumps again */
}

void game_update(Game *g, const Input *in, float dt)
{
    Player *pl = &g->pl;
    ui_update(g, dt);
    if (in->toggle_map) {                          /* plotter button (needs the plotter module) */
        Hotspot *b = &g->ui.hs[6];
        ui_click(g, (b->x0 + b->x1) / 2, (b->y0 + b->y1) / 2, 1);
    }
    if (g->ui.paused && in->use) { g->ui.paused = 0; return; }          /* "press any button to continue" */
    if (g->ui.paused || g->ui.prompt) return;     /* pause button / YES-NO question: everything stops */
    g->time += dt;
    if (in->floor_delta) game_load_floor(g, g->floor + in->floor_delta);
    if (g->end_state) { g->end_t += dt; return; }
    if (g->gyro_phase) {                          /* gyroscope trap running: one step every ~0.11 s */
        g->gyro_t += dt;
        if (g->gyro_t >= 0.11f) {
            g->gyro_t = 0;
            if (g->gyro_phase == 1) {                 /* 0x08176: a quarter turn to the right */
                pl->a += 1.5707963f;
                if (--g->gyro_turns <= 0) { g->gyro_phase = 2; snd_amiga_stop(0x32); }
            } else {                                  /* 0x0C9C2 / 0x081A4: one cell backward while free */
                static const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
                int h = ui_heading(g), bx = (int)pl->x - dx[h], by = (int)pl->y - dy[h];
                if (cell_type(g, bx, by) == 2 && robot_at(g, bx, by) < 0) { pl->x = bx + 0.5f; pl->y = by + 0.5f; }
                else { g->gyro_phase = 0; energy_use(g, 2); }
            }
        }
        return;
    }
    if (pl->damage >= GAUGE_MAX || pl->energy <= 0) {   /* destroyed / shut down: 0x0BC9C */
        ui_message(g, exe_str(EXE_DS + 0x67C5), 0xD);    /* VIPER-5 LINK TERMINATED! */
        g->end_state = g->gar_state == 0 ? 1 : 2;
        g->end_t = 0;
        return;
    }

    /* movement: speed ~2.6 cells/s, turn by mouse delta + stick/keys; the screen's movement
     * buttons work while held (original: "for continuous movement, hold down the arrows") */
    float move = in->move, turn_rate = in->turn_rate;
    switch (g->ui.hold_arrow) {
    case 0: move = 1; break;
    case 1: turn_rate = -1; break;
    case 2: turn_rate = 1; break;
    case 3: move = -1; break;
    }
    if (g->classic) classic_move(g, in, move, turn_rate, dt);
    else {
        pl->a += in->turn + turn_rate * 2.6f * dt;
        float fx = cosf(pl->a), fy = sinf(pl->a);
        float speed = 2.6f * dt;
        float mx = (fx * move - fy * in->strafe) * speed;
        float my = (fy * move + fx * in->strafe) * speed;
        if (g->ui.view_mode && (move || in->strafe)) g->ui.view_mode = 0;   /* leave a room panel */
        move_player(g, mx, my);
        if (move || in->strafe) pl->bob += dt;
    }
    if (g->denied_t > 0) g->denied_t -= dt;
    if (in->use && game_room_type(g)) game_room_activate(g);
    {                       /* doors slide open (port): toward open while game_door_open says so, else closed */
        int pcx = (int)pl->x, pcy = (int)pl->y;
        for (int y = pcy - 4; y <= pcy + 4; y++)
            for (int x = pcx - 4; x <= pcx + 4; x++) {
                if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H || (g->maze.cell[y][x] & 15) != 3) continue;
                float *a = &g->door_amt[y][x];
                if (game_door_open(g, x, y)) { *a += dt / 0.3f; if (*a > 1) *a = 1; }
                else { *a -= dt / 0.4f; if (*a < 0) *a = 0; }
            }
    }
    {                                                         /* traps: on entering a cell (0x04D54) */
        int cx = (int)pl->x, cy = (int)pl->y;
        if (cx != g->last_cx || cy != g->last_cy) {
            g->last_cx = cx; g->last_cy = cy;
            g->ui.sel = -1;               /* choosing is over once the Viper moves on (0x0720C waits for the second click) */
            game_asound(g, 0x1A);         /* Amiga: the step (VX2 0x197F8 after every move, sample 23) */
            if (g->ui.lmode == 1) game_plot(g, cx, cy, 1);          /* 0x0A9EA: plotter on */
            int ri = robot_at(g, cx, cy);
            if (ri >= 0) push_robot(g, ri, cx, cy);
            int c = (g->maze.cell[cy][cx] >> 4) & 0x7F;
            if ((g->maze.cell[cy][cx] & 15) != 3 && c >= 0x3B && c <= 0x40) trap(g, c);      /* rooms too (0x04D54) */
            if ((g->maze.cell[cy][cx] & 15) == 3) game_sound(g, SND_DOOR);   /* 0x0BFDA after a door step */
            /* port addition: walking over an object picks it up into the first free
             * holding box; the original way (object window -> holding box) stays. In the
             * rooms too: that is where the data disks lie */
            int t = g->maze.cell[cy][cx] & 15, oc = (g->maze.cell[cy][cx] >> 4) & 0x7F;
            if ((t == 2 || t >= 4) && oc >= 1 && oc <= 0x51 && oc != 0x41 && !(oc >= 0x3B && oc <= 0x40) &&
                game_is_lit(g, cx, cy)) {
                for (int i = 0; i < 10; i++)
                    if (!g->inv[i]) {
                        g->inv[i] = oc;
                        g->maze.cell[cy][cx] &= (uint16_t)~0x7F0;
                        ui_message(g, item_name(oc), 7);
                        game_sound(g, SND_OBJECT);
                        break;
                    }
            }
        }
    }
    {   /* Amiga style: the room's hum while the Viper is inside (VX2 0x19C40, table 0x2208A): storage only
         * while the force field is on, the computer room only once Gar is dead */
        int t = game_room_type(g), want = -1;
        if (snd_amiga_style() && t >= 4 && t < 13) {
            int idx = t - 4;
            if ((idx == 5 && g->storage_open[g->floor]) || (idx == 6 && !(g->gar_state & 1))) idx = -1;
            if (idx >= 0) want = g->ami_room_fx[idx];
        }
        if (want != g->ami_room_playing) {
            if (g->ami_room_playing >= 0) snd_amiga_stop(g->ami_room_playing);
            if (want >= 0) snd_amiga(want);
            g->ami_room_playing = want;
        }
    }
    if (pl->fire_cd > 0) pl->fire_cd -= dt;
    if (in->fire && g->ui.weapon_on && pl->fire_cd <= 0) { pl->fire_cd = 0.3f; fire(g, in); }

    g->tick_acc += dt * 18.2065f;
    while (g->tick_acc >= 1.0f) { g->tick_acc -= 1.0f; timer_tick(g); }
    check_engage(g);
    {                                                         /* short range sensor 0x0B39C */
        int px = (int)pl->x, py = (int)pl->y, near1 = 0, near3 = 0;
        for (int i = 0; i < MAX_ROBOTS; i++) {
            if (!g->robots[i].alive) continue;
            int ddx = abs(g->robots[i].cx - px), ddy = abs(g->robots[i].cy - py);
            int d = ddx > ddy ? ddx : ddy;
            near1 |= d <= 1; near3 |= d <= 3;
        }
        g->sensor = near1 ? 0xD : near3 ? 7 : 0xB;
    }
    for (int i = 0; i < MAX_ROBOTS; i++) {                    /* glide to the cell, animate */
        Robot *r = &g->robots[i];
        if (!r->alive) continue;
        r->anim += dt;
        if (r->flash > 0) r->flash -= dt;
        float k = dt * 5.0f > 1 ? 1 : dt * 5.0f;
        r->x += (r->cx + 0.5f - r->x) * k;
        r->y += (r->cy + 0.5f - r->y) * k;
    }
    for (int i = 0; i < MAX_FX; i++)
        if (g->fx[i].on && (g->fx[i].t += dt) > 4 / 18.2f) g->fx[i].on = 0;
}
