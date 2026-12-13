/* Software raycaster for the RIGHT MONITOR: walls from HALL1, room back walls from ROOMS,
 * robots from GUARDS (original LOD frames). The view is rendered at UI_SCALE into the window
 * (VIEW_X0..VIEW_W in original 320x200 coordinates); the rest of the screen is ui.c. */
#include "viper.h"
#include <math.h>
#include <string.h>

/* the original's view (HALL pieces): the front wall one cell ahead is 64 px wide in the 130 px monitor and the near
 * side wall at the monitor edge twice its height -> about 91 degrees, camera at the rear edge of its cell */
#define FOV (2.0f * 0.7932f)              /* 2 * atan(65 / 64) */
#define WALL_H (38.0f / 64.0f)           /* wall height in cell widths (front piece 64x38) */
#define ROBOT_H (WALL_H * 34.0f / 38.0f) /* guard sheet is 34 px high vs 38 px wall */

#define VX (VIEW_X0 * UI_SCALE)
#define VY (VIEW_Y0 * UI_SCALE)
#define VW (VIEW_W * UI_SCALE)
#define VH (VIEW_H * UI_SCALE)

static float zbuf[VW];
static float cam_x, cam_y;      /* camera: the Viper, pulled back toward the door inside rooms */

static inline uint32_t pal(uint8_t c) { return ega_rgb[c < 48 ? c : 0]; }
static inline uint32_t *px_at(uint32_t *fb, int x, int y) { return fb + (VY + y) * SCR_W + VX + x; }

static void draw_walls(Game *g, uint32_t *fb, float ppd)
{
    const Maze *m = &g->maze;
    float dx = cosf(g->pl.a), dy = sinf(g->pl.a);
    float plen = tanf(FOV / 2);
    float px = -dy * plen, py = dx * plen;     /* camera plane */

    for (int col = 0; col < VW; col++) {
        float cx = 2.0f * col / VW - 1.0f;
        float rx = dx + px * cx, ry = dy + py * cx;
        int mx = (int)cam_x, my = (int)cam_y;
        float ddx = rx == 0 ? 1e30f : fabsf(1.0f / rx);
        float ddy = ry == 0 ? 1e30f : fabsf(1.0f / ry);
        int sx = rx < 0 ? -1 : 1, sy = ry < 0 ? -1 : 1;
        float side_x = rx < 0 ? (cam_x - mx) * ddx : (mx + 1.0f - cam_x) * ddx;
        float side_y = ry < 0 ? (cam_y - my) * ddy : (my + 1.0f - cam_y) * ddy;
        int side = 0, hit = 0, steps = 0;
        float door_u = 0;
        /* a door: the wall with the lit doorway; closed it is opaque, opening it stays in place and only the
         * doorway triangle opens (its two leaves slide apart), drawn over what lies behind it */
        int has_door = 0, dside = 0, dlx = 0, dly = 0;
        float ddist = 0, dwu = 0, damt = 0;
        while (!hit && steps++ < 128) {
            if (side_x < side_y) { side_x += ddx; mx += sx; side = 0; }
            else                 { side_y += ddy; my += sy; side = 1; }
            if (maze_solid(m, mx, my)) hit = 1;
            else if ((m->cell[my][mx] & 15) == 3 && !has_door) {
                float d = side == 0 ? side_x - ddx : side_y - ddy;
                float w = side == 0 ? cam_y + d * ry : cam_x + d * rx;
                w -= floorf(w);
                if ((side == 0 && rx < 0) || (side == 1 && ry > 0)) w = 1.0f - w;
                if (g->door_amt[my][mx] <= 0.001f) { hit = 2; door_u = w; }
                else {
                    has_door = 1; ddist = d; dwu = w; damt = g->door_amt[my][mx]; dside = side;
                    dlx = mx - (side == 0 ? sx : 0); dly = my - (side == 1 ? sy : 0);
                }
            }
        }
        float dist = side == 0 ? side_x - ddx : side_y - ddy;
        if (dist < 0.02f) dist = 0.02f;
        zbuf[col] = dist;

        float wx = side == 0 ? cam_y + dist * ry : cam_x + dist * rx;
        wx -= floorf(wx);
        if ((side == 0 && rx < 0) || (side == 1 && ry > 0)) wx = 1.0f - wx;
        if (hit == 2) wx = door_u;

        const Image *tex = hit == 2 ? &g->wall_tex_v : &g->wall_tex;   /* door: wall with the lit doorway */
        /* the open cell in front of the wall: inside a room the wall opposite its door is the room's
         * back wall = its ROOMS.SDW picture (the original fills the monitor with it, doubled) */
        int lx = mx - (side == 0 ? sx : 0), ly = my - (side == 1 ? sy : 0);
        int lt = (lx >= 0 && ly >= 0 && lx < MAZE_W && ly < MAZE_H) ? (m->cell[ly][lx] & 15) : 1;
        if (lt >= 4) {
            static const int ddx[4] = { 1, -1, 0, 0 }, ddy[4] = { 0, 0, 1, -1 };
            int door = -1;
            for (int k = 0; k < 4 && door < 0; k++) {
                int nx = lx + ddx[k], ny = ly + ddy[k];
                if (nx >= 0 && ny >= 0 && nx < MAZE_W && ny < MAZE_H && (m->cell[ny][nx] & 15) == 3) door = k;
            }
            for (int k = 0; k < 4 && door < 0; k++) {       /* arrival turbolift: open side */
                int nx = lx + ddx[k], ny = ly + ddy[k];
                if (nx >= 0 && ny >= 0 && nx < MAZE_W && ny < MAZE_H && (m->cell[ny][nx] & 15) == 2) door = k;
            }
            if (door >= 0 && mx == lx - ddx[door] && my == ly - ddy[door]) tex = game_room_tex(g, lt);
        }
        int dark = !game_is_lit(g, lx, ly);
        /* the diagonal strut of the original's side panels, fixed to the wall (the same from every direction):
         * at 45 degrees, from 0.14 of the panel at the top to 0.76 at the bottom, alternating left/right */
        int strut = hit == 1 && tex == &g->wall_tex;
        if (strut) {            /* only where a corridor runs along the wall; a wall that ends a corridor stays plain */
            int ax = side == 0 ? 0 : 1, ay = side == 0 ? 1 : 0;
            int n1 = maze_solid(m, lx - ax, ly - ay), n2 = maze_solid(m, lx + ax, ly + ay);
            strut = !(n1 && n2);
        }
        float st = 0;
        if (strut) {            /* the direction alternates from panel to panel (zigzag, as in the original) */
            float a = side == 0 ? cam_y + dist * ry : cam_x + dist * rx;
            st = a - floorf(a);
            if (((int)floorf(a)) & 1) st = 1 - st;
        }

        float hpx = WALL_H * ppd / dist;
        float top = VH / 2.0f - hpx / 2.0f;
        int y0 = (int)top, y1 = (int)(top + hpx);
        int tx = (int)(wx * tex->w);
        if (tx >= tex->w) tx = tex->w - 1;
        int ya = y0 < 0 ? 0 : y0, yb = y1 > VH ? VH : y1;
        for (int y = 0; y < ya; y++) *px_at(fb, col, y) = 0;            /* ceiling: black */
        for (int y = ya; y < yb; y++) {
            int ty = (int)((y - top) / hpx * tex->h);
            if (ty < 0) ty = 0;
            if (ty >= tex->h) ty = tex->h - 1;
            uint8_t ci = tex->px[ty * tex->w + tx];
            if (ci == 254) {                             /* wall noise: per cell and texel, never a repeating tile */
                uint32_t h = (uint32_t)lx * 73856093u ^ (uint32_t)ly * 19349663u ^ (uint32_t)side * 83492791u ^
                             (uint32_t)tx * 2654435761u ^ (uint32_t)ty * 40503u;
                h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15;
                ci = g->noise_lut ? g->noise_lut[h & 255] : 0;
            }
            if (strut && ty >= 12 && ty < tex->h - 12) {
                static const uint8_t seq_dos[8] = { 9, 6, 6, 6, 9, 1, 1, 9 };    /* as in the side pieces */
                static const uint8_t seq_ami[8] = { 22, 21, 21, 21, 22, 23, 23, 22 };
                const uint8_t *seq = g->style ? seq_ami : seq_dos;
                float v = (float)ty / tex->h, b = 0.14f + 0.62f * v;
                float d1 = ((1 - st) - b) / 0.05f;
                if (d1 > -1 && d1 < 1) ci = seq[(int)((d1 + 1) * 4) & 7];
            }
            uint32_t c = pal(ci);
            if (dark) c = 0;                             /* unlit area: "you cannot see unlit areas" */
            *px_at(fb, col, y) = c;
        }
        for (int y = yb; y < VH; y++) *px_at(fb, col, y) = 0;          /* floor: black */
        if (has_door) {                          /* the opening door in front of it */
            const Image *dt = &g->wall_tex_v;
            static const uint8_t *tri_for;
            static int tri_l[256], tri_r[256];
            uint8_t white = g->style ? 19 : 15;
            if (tri_for != dt->px) {                    /* the doorway triangle: the white span of each texture row */
                for (int r = 0; r < dt->h && r < 256; r++) {
                    tri_l[r] = -1; tri_r[r] = -2;
                    for (int c = 0; c < dt->w; c++)
                        if (dt->px[r * dt->w + c] == white) { if (tri_l[r] < 0) tri_l[r] = c; tri_r[r] = c; }
                }
                tri_for = dt->px;
            }
            (void)dside;
            float dh = WALL_H * ppd / (ddist < 0.02f ? 0.02f : ddist), dtop = VH / 2.0f - dh / 2.0f;
            int dtx = (int)(dwu * dt->w);
            if (dtx >= dt->w) dtx = dt->w - 1;
            int dya = (int)dtop < 0 ? 0 : (int)dtop, dyb = (int)(dtop + dh) > VH ? VH : (int)(dtop + dh);
            int ddark = !game_is_lit(g, dlx, dly);
            for (int y = dya; y < dyb; y++) {
                int ty = (int)((y - dtop) / dh * dt->h);
                if (ty < 0) ty = 0;
                if (ty >= dt->h) ty = dt->h - 1;
                if (tri_l[ty] >= 0) {
                    float c = (tri_l[ty] + tri_r[ty]) * 0.5f, hw = (tri_r[ty] - tri_l[ty] + 1) * 0.5f;
                    if (fabsf(dtx - c) < damt * hw + 0.5f && dtx >= tri_l[ty] - 1 && dtx <= tri_r[ty] + 1) continue;
                    if (damt > 0.97f && dtx >= tri_l[ty] - 1 && dtx <= tri_r[ty] + 1 && dt->px[ty * dt->w + dtx] == white) continue;
                }
                *px_at(fb, col, y) = ddark ? 0 : pal(dt->px[ty * dt->w + dtx]);
            }
            zbuf[col] = ddist;
        }
    }
}

typedef struct { float dist; int idx; int kind; int slot; } SprRef;   /* kind 0 robot, 1 effect, 2 object */
#define MAX_OBJ_SPR 64
static float obj_pos[MAX_OBJ_SPR][2];

/* rect (optional) receives the screen rectangle of the sprite inside the view */
static void draw_sprite_img(uint32_t *fb, const Image *img, int fx, int fy, int fw, int fh,
                            float sx_center, float bottom, float hpx, float dist, int flash, int *rect)
{
    float wpx = hpx * fw / fh;
    int x0 = (int)(sx_center - wpx / 2), x1 = (int)(sx_center + wpx / 2);
    int y0 = (int)(bottom - hpx), y1 = (int)bottom;
    if (rect) { rect[0] = x0; rect[1] = y0; rect[2] = x1; rect[3] = y1; }
    for (int x = x0 < 0 ? 0 : x0; x < x1 && x < VW; x++) {
        if (zbuf[x] < dist) continue;
        int tx = fx + (int)((x - x0) / wpx * fw);
        for (int y = y0 < 0 ? 0 : y0; y < y1 && y < VH; y++) {
            int ty = fy + (int)((y - y0) / hpx * fh);
            uint8_t c = img->px[ty * img->w + tx];
            if (c == 255) continue;
            *px_at(fb, x, y) = flash ? 0xFFFFFF : pal(c);
        }
    }
}

static void draw_sprites(Game *g, uint32_t *fb, float ppd)
{
    SprRef list[MAX_ROBOTS + MAX_FX + MAX_OBJ_SPR];
    int n = 0;
    float dx = cosf(g->pl.a), dy = sinf(g->pl.a);
    for (int i = 0; i < MAX_ROBOTS; i++)
        if (g->robots[i].alive && game_is_lit(g, (int)g->robots[i].x, (int)g->robots[i].y)) {
            float rx = g->robots[i].x - cam_x, ry = g->robots[i].y - cam_y;
            list[n++] = (SprRef){ rx * dx + ry * dy, i, 0, 0 };
        }
    for (int i = 0; i < MAX_FX; i++)
        if (g->fx[i].on) {
            float rx = g->fx[i].x - cam_x, ry = g->fx[i].y - cam_y;
            list[n++] = (SprRef){ rx * dx + ry * dy, i, 1, 0 };
        }
    /* objects and traps lying in corridor cells (the original shows the one in the cell ahead), lit only,
     * not under a robot and not in the Viper's own cell (that one is in the floor window) */
    int pcx = (int)g->pl.x, pcy = (int)g->pl.y, nobj = 0;
    for (int y = pcy - 7; y <= pcy + 7; y++)
        for (int x = pcx - 7; x <= pcx + 7; x++) {
            if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H || (x == pcx && y == pcy) || nobj >= MAX_OBJ_SPR) continue;
            int c = g->maze.cell[y][x], code = (c >> 4) & 0x7F;
            if ((c & 15) != 2 || code < 1 || code > 0x51 || (c & 0x7000) || !game_is_lit(g, x, y)) continue;
            float rx = x + 0.5f - cam_x, ry = y + 0.5f - cam_y, d = rx * dx + ry * dy;
            if (d < 0.3f) continue;
            obj_pos[nobj][0] = x + 0.5f; obj_pos[nobj][1] = y + 0.5f;
            list[n++] = (SprRef){ d, code, 2, nobj++ };
        }
    for (int i = 1; i < n; i++)                 /* far to near */
        for (int j = i; j > 0 && list[j].dist > list[j - 1].dist; j--) {
            SprRef t = list[j]; list[j] = list[j - 1]; list[j - 1] = t;
        }
    float plen = tanf(FOV / 2);
    g->spr_n = 0;
    for (int k = 0; k < n; k++) {
        float depth = list[k].dist;
        if (depth < 0.15f) continue;
        float ox, oy;
        if (list[k].kind == 0)      { ox = g->robots[list[k].idx].x; oy = g->robots[list[k].idx].y; }
        else if (list[k].kind == 2) { ox = obj_pos[list[k].slot][0];  oy = obj_pos[list[k].slot][1]; }
        else                        { ox = g->fx[list[k].idx].x;     oy = g->fx[list[k].idx].y; }
        float rx = ox - cam_x, ry = oy - cam_y;
        float lateral = -rx * dy + ry * dx;
        if (list[k].kind == 0) lateral += g->robots[list[k].idx].sway * (0.5f / 32.0f);   /* byte 3 sway */
        float sx = VW / 2.0f * (1.0f + lateral / (depth * plen));
        float floor_y = VH / 2.0f + (WALL_H / 2.0f) * ppd / depth;
        if (list[k].kind == 0) {
            Robot *r = &g->robots[list[k].idx];
            GuardGfx *gg = &g->guards[r->type];
            float hpx = ROBOT_H * ppd / depth;
            /* the guard sheet's fixed frames (rects 1775:0FFA): tiny 8x10, small 16x21, near 32x34 at x 24/56/88
             * (Amiga style: own sheet, near frames at the same x, tiny 16x10 at 120, small 24x21 at 136) */
            static const int FXD[5] = { 0, 8, 24, 56, 88 }, FWD[5] = { 8, 16, 32, 32, 32 };
            static const int FXA[5] = { 120, 136, 24, 56, 88 }, FWA[5] = { 16, 24, 32, 32, 32 }, FH[5] = { 10, 21, 34, 34, 34 };
            int ami = g->style && g->guards_ami[r->type].px;
            const int *FX = ami ? FXA : FXD, *FW = ami ? FWA : FWD;
            const Image *sheet = ami ? &g->guards_ami[r->type] : &gg->sheet;
            int f;
            /* the original's frames by distance in cells: near in the next cell, small 2 cells, tiny further */
            float pd = (r->x - g->pl.x) * dx + (r->y - g->pl.y) * dy;
            if (pd >= 2.5f) f = 0;
            else if (pd >= 1.5f) f = 1;
            else f = 2 + r->frame;                     /* frame 0 at rest, the attack sequence animates */
            float fh_scaled = f < 2 ? hpx * FH[f] / 34.0f : hpx;
            int rect[4];
            draw_sprite_img(fb, sheet, FX[f], 0, FW[f], FH[f], sx, floor_y, fh_scaled, depth, r->flash > 0, rect);
            if (g->spr_n < MAX_ROBOTS) {
                g->spr[g->spr_n].robot = list[k].idx;
                g->spr[g->spr_n].x0 = rect[0]; g->spr[g->spr_n].y0 = rect[1];
                g->spr[g->spr_n].x1 = rect[2]; g->spr[g->spr_n].y1 = rect[3];
                g->spr[g->spr_n].depth = depth;
                g->spr[g->spr_n].frame = f;
                g->spr[g->spr_n].fx = FX[f]; g->spr[g->spr_n].fy = 0;
                g->spr[g->spr_n].fw = FW[f]; g->spr[g->spr_n].fh = FH[f];
                g->spr_n++;
            }
        } else {
            /* destroyed robot 0x05EE6: BLAST.SDW slices 0..3, one timer tick each, where the robot stood */
            if (list[k].kind == 2) {          /* object on the floor (0x05A38: small icon, rects 1775:0B1C + 8c) */
                int c = list[k].idx;
                long r = EXE_FAR + 0x0B1C + c * 8;
                int x0 = exe_u16(r), y0 = exe_u16(r + 2), x1 = exe_u16(r + 4), y1 = exe_u16(r + 6);
                const Image *src = &g->objs;
                if (g->style && g->objs_ami3d.px && c >= 1 && c <= 0x51) {     /* Amiga small icon */
                    int s = c - 1; x0 = 262 + 16 * (s / 22); y0 = 1 + 9 * (s % 22); x1 = x0 + 9; y1 = y0 + 7;
                    src = &g->objs_ami3d;
                }
                if (x1 <= x0 || y1 <= y0) continue;
                float hpx = ROBOT_H * ppd / depth * (y1 - y0 + 1) / 34.0f * 2.0f;   /* twice the original size: visible in free 3D */
                draw_sprite_img(fb, src, x0, y0, x1 - x0 + 1, y1 - y0 + 1, sx, floor_y, hpx, depth, 0, NULL);
                continue;
            }
            /* destroyed robot 0x05EE6: BLAST frames 0..3 (32x34, like a near robot frame), one tick each */
            Effect *e = &g->fx[list[k].idx];
            int frame = (int)(e->t * 18.2f);
            float hpx = ROBOT_H * ppd / depth;
            if (g->style && g->blast_ami.px) {         /* Amiga: big, medium, small fireball over the same time */
                frame = (int)(e->t * 18.2f * 3 / 4);
                if (frame > 2) continue;
                draw_sprite_img(fb, &g->blast_ami, 32 * frame, 0, 32, 34, sx, floor_y, hpx, depth - 0.05f, 0, NULL);
                continue;
            }
            if (frame > 3 || !g->blast.px) continue;
            draw_sprite_img(fb, &g->blast, 32 * frame, 0, 32, g->blast.h, sx, floor_y, hpx, depth - 0.05f, 0, NULL);
        }
    }
}

void render_view(Game *g, uint32_t *fb)
{
    float ppd = (VW / 2.0f) / tanf(FOV / 2);
    cam_x = g->pl.x; cam_y = g->pl.y;
    /* inside a room the original shows the whole back-wall picture (doubled, 128x76): stand 0.75
     * cells in front of it, i.e. the room centre moved a quarter cell toward the door */
    int px = (int)g->pl.x, py = (int)g->pl.y;
    if (px >= 0 && py >= 0 && px < MAZE_W && py < MAZE_H && (g->maze.cell[py][px] & 15) >= 4) {
        static const int ddx[4] = { 1, -1, 0, 0 }, ddy[4] = { 0, 0, 1, -1 };
        int door = -1;
        for (int pass = 0; pass < 2 && door < 0; pass++)
            for (int k = 0; k < 4 && door < 0; k++) {
                int nx = px + ddx[k], ny = py + ddy[k];
                if (nx < 0 || ny < 0 || nx >= MAZE_W || ny >= MAZE_H) continue;
                int t = g->maze.cell[ny][nx] & 15;
                if (t == (pass ? 2 : 3)) door = k;
            }
        /* rooms: from the room centre the back wall (0.5 away) fills the monitor like the original's doubled picture */
        if (door >= 0) { cam_x = px + 0.5f; cam_y = py + 0.5f; }
    }
    draw_walls(g, fb, ppd);
    draw_sprites(g, fb, ppd);
    if (g->ui.paused)                            /* paused: the original turns the screen red */
        for (int y = 0; y < VH; y++)
            for (int x = 0; x < VW; x++) {
                uint32_t c = *px_at(fb, x, y);
                uint32_t l = (((c >> 16) & 0xFF) + ((c >> 8) & 0xFF) + (c & 0xFF)) / 3;
                *px_at(fb, x, y) = (0x40 + l * 3 / 4) << 16;
            }
}

void render_frame(Game *g, uint32_t *fb)
{
    ui_compose(g, fb);
    if (!g->ui.view_mode) render_view(g, fb);     /* room panels (turbolift, communication) replace it */
    ui_draw_overlay(g, fb);
}
