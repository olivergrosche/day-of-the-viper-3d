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

/* ------------------------------------------------------------------ classic view (port 1.1)
 * The right monitor as the original composes it (0x03F1E): HALL pieces (rects 1775:0DAC + 8k, bottom-left
 * anchored, 0 = clear) for the cell ahead, the depth-2 front and the depth-1 and near sides, door colour lines
 * (0x04EDE), the room picture inside a room (0x052BC), the object in the cell ahead (0x05A38, small icon at
 * 243,87), robots 3 / 2 cells ahead (tiny at 240,87 / small at 240,92, bottom-left) and the robot in the cell
 * ahead (near frame at 234,100). All in original 320x200 coordinates, drawn at UI_SCALE. */
static void cl_px(uint32_t *fb, int x, int y, uint32_t c)
{
    if (x < VIEW_X0 || y < VIEW_Y0 || x >= VIEW_X0 + VIEW_W || y >= VIEW_Y0 + VIEW_H) return;
    uint32_t *p = fb + y * UI_SCALE * SCR_W + x * UI_SCALE;
    for (int j = 0; j < UI_SCALE; j++, p += SCR_W)
        for (int i = 0; i < UI_SCALE; i++) p[i] = c;
}

/* rect of a sheet drawn with its bottom-left corner at (x, yb); scale 1 = 1:1 (BLAST at a distance smaller) */
static void cl_blit(uint32_t *fb, const Image *img, int x0, int y0, int w, int h, int x, int yb, int skip0, int flash)
{
    if (!img || !img->px) return;
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            int sx = x0 + xx, sy = y0 + yy;
            if (sx < 0 || sy < 0 || sx >= img->w || sy >= img->h) continue;
            uint8_t c = img->px[sy * img->w + sx];
            if (c == 255 || (skip0 && c == 0)) continue;
            cl_px(fb, x + xx, yb - h + 1 + yy, flash ? 0xFFFFFF : pal(c));
        }
}

static void cl_blit_scaled(uint32_t *fb, const Image *img, int x0, int y0, int w, int h, int cx, int yb, float sc)
{
    int dw = (int)(w * sc + 0.5f), dh = (int)(h * sc + 0.5f);
    if (dw < 1 || dh < 1) return;
    for (int yy = 0; yy < dh; yy++)
        for (int xx = 0; xx < dw; xx++) {
            int sx = x0 + xx * w / dw, sy = y0 + yy * h / dh;
            uint8_t c = img->px[sy * img->w + sx];
            if (c == 255) continue;
            cl_px(fb, cx - dw / 2 + xx, yb - dh + 1 + yy, pal(c));
        }
}

static void cl_piece(Game *g, uint32_t *fb, int k, int x, int yb)
{
    long r = EXE_FAR + 0x0DAC + k * 8;
    int x0 = exe_u16(r), y0 = exe_u16(r + 2), x1 = exe_u16(r + 4), y1 = exe_u16(r + 6);
    cl_blit(fb, &g->hall_dos[g->hall_page & 1], x0, y0, x1 - x0 + 1, y1 - y0 + 1, x, yb, 1, 0);
}

static int cl_type(const Game *g, int x, int y)          /* raw cell type, outside = wall */
{
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return 1;
    return g->maze.cell[y][x] & 15;
}
static int cl_side(const Game *g, int x, int y)          /* for the side pieces: 1 wall, 2 open, 3 door */
{
    int t = cl_type(g, x, y);
    return t == 2 || t == 3 ? t : 1;
}

static void cl_line(uint32_t *fb, int x0, int y0, int x1, int y1, uint32_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1, n = dx > dy ? dx : dy;
    for (int i = 0; i <= n; i++) cl_px(fb, x0 + (n ? (x1 - x0) * i / n : 0), y0 + (n ? (y1 - y0) * i / n : 0), c);
}

static void cl_door_line(Game *g, uint32_t *fb, int x, int y, int where)   /* 0x04EDE */
{
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return;
    int code = (g->maze.cell[y][x] >> 4) & 0x7F;
    if (code <= 0x78 || code >= 0x7E) return;
    static const int col[5] = { 6, 0xB, 7, 0xD, 0xF };                /* 0x0AD64 */
    uint32_t c = pal((uint8_t)col[code - 0x79]);
    switch (where) {
    case 1: cl_line(fb, 235, 97, 262, 97, c); break;
    case 2: cl_line(fb, 234, 88, 225, 92, c); break;
    case 3: cl_line(fb, 263, 88, 272, 92, c); break;
    case 4: cl_line(fb, 197, 107, 184, 113, c); cl_line(fb, 199, 107, 184, 114, c); break;
    case 5: cl_line(fb, 300, 107, 313, 113, c); cl_line(fb, 298, 107, 313, 114, c); break;
    }
}

static int cl_robot(const Game *g, int x, int y)
{
    for (int i = 0; i < MAX_ROBOTS; i++)
        if (g->robots[i].alive && g->robots[i].cx == x && g->robots[i].cy == y) return i;
    return -1;
}

/* a robot frame (f 0 tiny, 1 small, 2.. near) with its bottom-left at (x, yb); remembered for aiming */
static void cl_draw_robot(Game *g, uint32_t *fb, int ri, int f, int x, int yb, float depth)
{
    Robot *r = &g->robots[ri];
    static const int FXD[5] = { 0, 8, 24, 56, 88 }, FWD[5] = { 8, 16, 32, 32, 32 };
    static const int FXA[5] = { 120, 136, 24, 56, 88 }, FWA[5] = { 16, 24, 32, 32, 32 }, FH[5] = { 10, 21, 34, 34, 34 };
    int ami = g->style && g->guards_ami[r->type].px;
    const int *FX = ami ? FXA : FXD, *FW = ami ? FWA : FWD;
    const Image *sheet = ami ? &g->guards_ami[r->type] : &g->guards[r->type].sheet;
    cl_blit(fb, sheet, FX[f], 0, FW[f], FH[f], x, yb, 0, r->flash > 0);
    if (g->spr_n < MAX_ROBOTS) {
        g->spr[g->spr_n].robot = ri;
        g->spr[g->spr_n].x0 = (x - VIEW_X0) * UI_SCALE;           g->spr[g->spr_n].y0 = (yb - FH[f] + 1 - VIEW_Y0) * UI_SCALE;
        g->spr[g->spr_n].x1 = (x + FW[f] - VIEW_X0) * UI_SCALE;   g->spr[g->spr_n].y1 = (yb + 1 - VIEW_Y0) * UI_SCALE;
        g->spr[g->spr_n].depth = depth;
        g->spr[g->spr_n].frame = f;
        g->spr[g->spr_n].fx = FX[f]; g->spr[g->spr_n].fy = 0;
        g->spr[g->spr_n].fw = FW[f]; g->spr[g->spr_n].fh = FH[f];
        g->spr_n++;
    }
}

static void cl_draw_blasts(Game *g, uint32_t *fb, int px, int py, int fx, int fy)
{
    for (int i = 0; i < MAX_FX; i++) {
        Effect *e = &g->fx[i];
        if (!e->on) continue;
        int ex = (int)e->x, ey = (int)e->y, d = 0;
        for (int k = 1; k <= 3; k++) if (ex == px + fx * k && ey == py + fy * k) d = k;
        if (!d) continue;
        float sc = d == 1 ? 1.0f : d == 2 ? 0.62f : 0.3f;
        int cx = d == 1 ? 250 : 248, yb = d == 1 ? 100 : d == 2 ? 92 : 87;
        if (g->style && g->blast_ami.px) {
            int frame = (int)(e->t * 18.2f * 3 / 4);
            if (frame <= 2) cl_blit_scaled(fb, &g->blast_ami, 32 * frame, 0, 32, 34, cx, yb, sc);
        } else if (g->blast.px) {
            int frame = (int)(e->t * 18.2f);
            if (frame <= 3) cl_blit_scaled(fb, &g->blast, 32 * frame, 0, 32, g->blast.h, cx, yb, sc);
        }
    }
}

/* Amiga (VX2 0x19DE8 / 0x17B48): five strips from Hall.gfx, OR-ed into planes 0-2 of a cleared monitor; words:
 * near left, ahead (4 wall, 5 door, else the depth-1 left side), depth-2 ahead, depth-1 right, near right. Pieces
 * via the selection table (VX2 0x21D48) into the table 0x21C94 (source byte offset, first/last word mask, BLTSIZE,
 * words); page = +0 / +18 bytes alternating per step. Door colours (0x17C74..0x17E16) OR fixed pixel runs. */
static void cl_ami_piece(Game *g, uint32_t *fb, int k, int dest)
{
    const int16_t *e = g->ami_piece[k];
    int src = (uint16_t)e[0] + (g->hall_page & 1) * 18, h = ((uint16_t)e[3]) >> 6, w = e[4];
    int sx0 = (src % 40) * 8, sy0 = src / 40, dx0 = (dest % 40) * 8, dy0 = dest / 40;
    const Image *img = &g->hall_ami;
    for (int y = 0; y < h; y++)
        for (int wi = 0; wi < w; wi++) {
            uint16_t m = 0xFFFF;
            if (wi == 0) m &= (uint16_t)e[1];
            if (wi == w - 1) m &= (uint16_t)e[2];
            for (int b = 0; b < 16; b++) {
                if (!(m & (0x8000 >> b))) continue;
                int sx = sx0 + wi * 16 + b, sy = sy0 + y;
                if (sx >= img->w || sy >= img->h) continue;
                int c = (img->px[sy * img->w + sx] - 16) & 7;           /* planes 0-2 */
                if (c) cl_px(fb, dx0 + wi * 16 + b, dy0 + y, pal((uint8_t)(16 + c)));
            }
        }
}

static void cl_ami_runs(uint32_t *fb, const short (*runs)[3], int n, uint32_t c)
{
    for (int i = 0; i < n; i++) for (int x = runs[i][1]; x <= runs[i][2]; x++) cl_px(fb, x, runs[i][0], c);
}

static void cl_ami_door(Game *g, uint32_t *fb, int code, int where)
{
    if (code < 0x79 || code > 0x7D) return;
    static const uint8_t col[5] = { 9, 13, 3, 7, 15 };              /* VX2 0x21DA0 */
    uint32_t c = pal((uint8_t)(16 + col[code - 0x79]));
    static const short nl[8][3] = { {106,196,199}, {107,194,197}, {108,192,195}, {109,190,193}, {110,188,191}, {111,186,189}, {112,184,187}, {113,184,185} };
    static const short nr[8][3] = { {106,298,301}, {107,300,303}, {108,302,305}, {109,304,307}, {110,306,309}, {111,308,311}, {112,310,313}, {113,312,313} };
    static const short l1[7][3] = { {87,234,235}, {88,232,233}, {89,230,231}, {90,228,229}, {91,226,227}, {92,224,225}, {93,222,223} };
    static const short r1[7][3] = { {87,262,263}, {88,264,265}, {89,266,267}, {90,268,269}, {91,270,271}, {92,272,273}, {93,274,275} };
    static const short ah[1][3] = { {97,233,264} }, d2[1][3] = { {84,245,252} };
    switch (where) {
    case 0: cl_ami_runs(fb, nl, 8, c); break;
    case 1: cl_ami_runs(fb, l1, 7, c); break;
    case 2: cl_ami_runs(fb, d2, 1, c); break;
    case 3: cl_ami_runs(fb, r1, 7, c); break;
    case 4: cl_ami_runs(fb, nr, 8, c); break;
    case 5: cl_ami_runs(fb, ah, 1, c); break;
    }
}

static int cl_code(const Game *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= MAZE_W || y >= MAZE_H) return 0;
    return (g->maze.cell[y][x] >> 4) & 0x7F;
}

/* returns 1 when the room picture belongs at the front (word 6) */
static int cl_corridor_ami(Game *g, uint32_t *fb, int x, int y, int fx, int fy, int lx, int ly)
{
    int w[5], room = 0;
    int t = cl_type(g, x, y);
    #define SD(v) ((v) == 2 || (v) == 3 ? (v) : 1)
    if (t >= 4) {                                          /* inside a room: fixed pictures by the door's side */
        static const int ddx[4] = { 1, -1, 0, 0 }, ddy[4] = { 0, 0, 1, -1 };
        int dxd = 0, dyd = 0;
        for (int pass = 0; pass < 2 && !dxd && !dyd; pass++)
            for (int k = 0; k < 4; k++)
                if (cl_type(g, x + ddx[k], y + ddy[k]) == (pass ? 2 : 3)) { dxd = ddx[k]; dyd = ddy[k]; break; }
        if (fx == -dxd && fy == -dyd) { w[0] = 1; w[1] = 6; w[2] = w[3] = 6; w[4] = 1; room = 1; }
        else if (fx == dxd && fy == dyd) { w[0] = 1; w[1] = w[2] = w[3] = 5; w[4] = 1; }
        else if (lx == dxd && ly == dyd) { w[0] = 3; w[1] = w[2] = w[3] = 4; w[4] = 2; }
        else { w[0] = 2; w[1] = w[2] = w[3] = 4; w[4] = 3; }
    } else {
        int a = cl_type(g, x + fx, y + fy);
        if (a == 1 || a == 0) { w[1] = 4; w[2] = w[3] = 4; }
        else if (a == 3) { w[1] = 5; w[2] = w[3] = 5; }
        else {
            w[1] = SD(cl_type(g, x + fx + lx, y + fy + ly));
            w[2] = SD(cl_type(g, x + 2 * fx, y + 2 * fy));
            w[3] = SD(cl_type(g, x + fx - lx, y + fy - ly));
        }
        w[0] = SD(cl_type(g, x + lx, y + ly));
        w[4] = SD(cl_type(g, x - lx, y - ly));
    }
    #undef SD
    static const uint8_t sel[18] = { 0, 10, 20, 0, 40, 50, 30, 70, 60, 90, 100, 80, 120, 130, 110, 150, 160, 140 };
    cl_ami_piece(g, fb, sel[w[0]] / 10, 0x67E);
    if (w[1] != 6) cl_ami_piece(g, fb, sel[3 + w[1]] / 10, 0x97A);
    if (w[2] < 4) cl_ami_piece(g, fb, sel[8 + w[2]] / 10, 0x97E);
    if (w[3] < 4) cl_ami_piece(g, fb, sel[11 + w[3]] / 10, 0x980);
    cl_ami_piece(g, fb, sel[14 + w[4]] / 10, 0x68A);
    cl_ami_piece(g, fb, 17, 0x682);
    if (t < 4) {                                           /* door colours */
        int a = cl_type(g, x + fx, y + fy);
        if (cl_type(g, x + lx, y + ly) == 3) cl_ami_door(g, fb, cl_code(g, x + lx, y + ly), 0);
        if (a == 3) cl_ami_door(g, fb, cl_code(g, x + fx, y + fy), 5);
        else if (a != 1 && a != 0) {
            if (cl_type(g, x + fx + lx, y + fy + ly) == 3) cl_ami_door(g, fb, cl_code(g, x + fx + lx, y + fy + ly), 1);
            if (cl_type(g, x + 2 * fx, y + 2 * fy) == 3) cl_ami_door(g, fb, cl_code(g, x + 2 * fx, y + 2 * fy), 2);
            if (cl_type(g, x + fx - lx, y + fy - ly) == 3) cl_ami_door(g, fb, cl_code(g, x + fx - lx, y + fy - ly), 3);
        }
        if (cl_type(g, x - lx, y - ly) == 3) cl_ami_door(g, fb, cl_code(g, x - lx, y - ly), 4);
    }
    return room;
}

static void render_classic(Game *g, uint32_t *fb)
{
    for (int y = 0; y < VH; y++) for (int x = 0; x < VW; x++) *px_at(fb, x, y) = pal(0);
    g->spr_n = 0;
    static const int DX[5] = { 0, 0, 1, 0, -1 }, DY[5] = { 0, -1, 0, 1, 0 };
    int h = ui_heading(g), fx = DX[h], fy = DY[h], lx = fy, ly = -fx, rx = -fy, ry = fx;
    int x = (int)g->pl.x, y = (int)g->pl.y;
    if (!game_is_lit(g, x, y)) return;                     /* dark area without the photon emitter */
    int a1 = cl_type(g, x + fx, y + fy);
    int ami = g->style && g->ami_classic && g->hall_ami.px, room_pic = 0;
    if (ami) room_pic = cl_corridor_ami(g, fb, x, y, fx, fy, lx, ly);
    else if (a1 == 2) {
        cl_piece(g, fb, 15 - cl_side(g, x + 2 * fx, y + 2 * fy), 240, 97);
        cl_piece(g, fb, 9 - cl_side(g, x + fx + lx, y + fy + ly), 216, 97);
        cl_piece(g, fb, 12 - cl_side(g, x + fx + rx, y + fy + ry), 256, 97);
        cl_door_line(g, fb, x + fx + lx, y + fy + ly, 2);
        cl_door_line(g, fb, x + fx + rx, y + fy + ry, 3);
    } else if (a1 == 3) {
        cl_piece(g, fb, 15, 216, 116);
        cl_door_line(g, fb, x + fx, y + fy, 1);
    } else cl_piece(g, fb, 16, 216, 97);
    if (!ami) {
        cl_piece(g, fb, 3 - cl_side(g, x + lx, y + ly), 184, 116);
        cl_piece(g, fb, 6 - cl_side(g, x + rx, y + ry), 280, 116);
        cl_door_line(g, fb, x + lx, y + ly, 4);
        cl_door_line(g, fb, x + rx, y + ry, 5);
    }
    int t = cl_type(g, x, y);
    if (t > 3) {                                           /* inside a room, the door behind: its picture */
        int bt = cl_type(g, x - fx, y - fy);
        if (ami ? room_pic : (bt == 3 || bt == 2)) {
            const Image *rt = game_room_tex(g, t);
            if (rt && rt->px) cl_blit(fb, rt, 0, 0, rt->w, rt->h, 217, 60 + rt->h - 1, 0, 0);
        }
    }
    if (a1 == 2) {
        int r3 = cl_robot(g, x + 3 * fx, y + 3 * fy), r2 = cl_robot(g, x + 2 * fx, y + 2 * fy);
        if (cl_side(g, x + 2 * fx, y + 2 * fy) == 2 && r3 >= 0) cl_draw_robot(g, fb, r3, 0, 240, 87, 3.0f);
        if (r2 >= 0) cl_draw_robot(g, fb, r2, 1, 240, 92, 2.0f);
        else {
            int c = (g->maze.cell[y + fy][x + fx] >> 4) & 0x7F;
            if (c >= 1 && c <= 0x51) {                     /* the object in the cell ahead: small icon */
                long rr = EXE_FAR + 0x0B1C + c * 8;
                int x0 = exe_u16(rr), y0 = exe_u16(rr + 2), x1 = exe_u16(rr + 4), y1 = exe_u16(rr + 6);
                const Image *src = &g->objs;
                if (g->style && g->objs_ami3d.px) {
                    int s2 = c - 1; x0 = 262 + 16 * (s2 / 22); y0 = 1 + 9 * (s2 % 22); x1 = x0 + 9; y1 = y0 + 7;
                    src = &g->objs_ami3d;
                }
                if (x1 > x0 && y1 > y0) cl_blit(fb, src, x0, y0, x1 - x0 + 1, y1 - y0 + 1, 243, 87 + 7, 0, 0);
            }
        }
    }
    int r1 = cl_robot(g, x + fx, y + fy);
    if (r1 >= 0) {
        Robot *r = &g->robots[r1];
        cl_draw_robot(g, fb, r1, 2 + r->frame, 232 + r->sway, 100, 1.0f);
    }
    cl_draw_blasts(g, fb, x, y, fx, fy);
}

void render_view(Game *g, uint32_t *fb)
{
    if (g->classic) { render_classic(g, fb); goto paused; }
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
paused:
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
    ui_store_picture(g);
    ui_compose(g, fb);
    if (!g->ui.view_mode || (g->ui.view_mode == 4 && g->classic)) render_view(g, fb);     /* room panels (turbolift, communication) replace it */
    ui_draw_overlay(g, fb);
}
