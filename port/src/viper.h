/* Day of the Viper – 3D port (prototype)
 * Shared declarations. Data comes from the original DOS files (see REVERSE.md). */
#ifndef VIPER_H
#define VIPER_H

#include <stdint.h>

#define MAZE_W 39
#define MAZE_H 21
#define NUM_FLOORS 25

/* the original screen is 320x200 (EGA mode 0Dh); the port composes it at 4x */
#define ORIG_W 320
#define ORIG_H 200
#define UI_SCALE 4
#define SCR_W (ORIG_W * UI_SCALE)
#define SCR_H (ORIG_H * UI_SCALE)
/* RIGHT MONITOR (hotspot table 1775:0612): the 3D view replaces the original step view there */
#define VIEW_X0 184
#define VIEW_Y0 41
#define VIEW_W  130
#define VIEW_H  76

/* ---- original EGA palette ---- */
extern uint32_t ega_rgb[48];                      /* 0..15 DOS colours, 16..47 Amiga palette */
void palette_from_exe(void);
                       /* the game's own EGA palette (DS:0x4E80) */

/* ---- indexed images (decoded from SDW) ---- */
typedef struct {
    int w, h;
    uint8_t *px;            /* w*h colour indices, top-down; 255 = transparent */
} Image;

int  img_load_sdw(Image *img, const char *path);           /* PICS\*.SDW, 320 wide */
int  img_load_guard(Image *img, const char *path);         /* GUARDS\*.SDW */
void img_crop(Image *dst, const Image *src, int x, int y, int w, int h);
void img_free(Image *img);

/* ---- maze ---- */
typedef struct {
    uint16_t cell[MAZE_H][MAZE_W];   /* bits 0-3 type: 1 wall, 2 floor, 3 door, 4 room (template),
                                        5 turbolift, 6-12 special rooms, 13-15 rooms; 4-10 content;
                                        11 hidden; 12-14 robot slot+1 (see REVERSE.md) */
    uint8_t  room_pic[MAZE_H][MAZE_W];
    uint8_t  seen[MAZE_H][MAZE_W];
} Maze;

int maze_load(Maze *m, const char *path);
int maze_solid(const Maze *m, int x, int y);       /* walls only (types 0/1): what the raycaster hits */

/* ---- original program file (exe.c): tables are read from the user's VIPER.EXE / ENEMY.PE ---- */
#define EXE_DS  0x18D40L   /* DGROUP (DS = 0x18D4) */
#define EXE_FAR 0x17750L   /* far data segment 0x1775 */
int exe_load(const char *datadir);
uint16_t exe_u16(long lin);
const char *exe_str(long lin);

/* ---- floor generator (gen.c) = gen_floor 0x03278 + run_maze_script 0x03876 ----
 * Floor = the 22 state words stored after the cells in MAZE<n>.WK */
typedef struct {
    int maze, building, floor;            /* DS:0xA3E2, 0x9A9C (1..5), 0x8E16 (1..5) */
    int start_x, start_y, start_dir;      /* DS:0x9DA4, 0xA08C, 0xA2AC */
    int slots[6];                         /* DS:0xA2AE: the storage room's 6 cubicles */
    int beacon_x, beacon_y, beacon_dir;   /* DS:0xA2C2, 0xA2E4, 0xA092: transport beacon (0 = none) */
    int guard_types[8];                   /* DS:0xA3B8[7]: robot type per slot (cell bits 12-14 = slot+1) */
    int guard_slot;                       /* DS:0xA450: slot of the last loaded robot type */
    int robots_left, robots_start;        /* DS:0xA09C, 0xA452 */
} Floor;

void     ms_srand(unsigned seed);         /* Microsoft C 5.x srand/rand */
int      ms_rand(void);
uint32_t ms_state(void);
void     ms_set_state(uint32_t s);
int      game_random(int n);              /* random 0x01EF2 = rand() % n */
void gen_floor(Maze *m, Floor *f, int maze);   /* m holds the template MAZE<maze>.SDW */
void gen_new_game_fixup(Maze *m);
const char *item_name(int code);
void item_rect(int code, int *x0, int *y0, int *x1, int *y1);
int  weapon_item(int level);           /* item code of a weapon level (table 1775:0086) */
int  shield_item(int level);           /* item code of a shield level (table 1775:00A8) */
int  gentest_main(const char *datadir, int argc, char **argv);   /* --gendump / --findseed */

/* ---- sprites / robots ---- */
#define MAX_FRAMES 8
typedef struct {
    Image sheet;
    int nframes;
    int fx[MAX_FRAMES], fw[MAX_FRAMES];   /* frame columns inside the sheet */
    int fy[MAX_FRAMES], fh[MAX_FRAMES];   /* frame rows (bounding box) */
} GuardGfx;

#define MAX_ROBOTS 48
typedef struct {
    int alive;
    int type;              /* GUARDn = robot type (table 1775:112A + 32*type) */
    int slot;              /* guard slot of the floor (cell bits 12-14 = slot+1) */
    int cx, cy;            /* the cell it stands in (the original keeps robots in the cells) */
    float x, y;            /* drawn position: glides to the cell centre after a step */
    float hp, maxhp;       /* table byte 4 */
    float cooldown;
    float anim;
    int   frame;           /* near frame 0..2 (only the attack sequence changes it, 0x06222) */
    int   sway;            /* x offset of the front robot from 232 in original pixels (table byte 3) */
    float flash;           /* hit flash timer */
    int   awake;
} Robot;

#define MAX_FX 32
typedef struct { int on; float x, y, t; } Effect;

/* ---- original screen + panels (ui.c) ---- */
#define MAX_HOTSPOTS 64
typedef struct { int x0, y0, x1, y1; char name[40]; } Hotspot;
#define LM_W 136                   /* left monitor picture (0..135, 42..115), 4 modes in the original */
#define LM_H 74
typedef struct {
    uint8_t scr[ORIG_H][ORIG_W];   /* the 320x200 screen in EGA colour indices */
    Image mainscrn, objs;          /* objs: untouched OBJS.SDW (icons, lights, pressed buttons) */
    Image objs_ami, misc_ami;      /* Amiga Objects.gfx / Misc.gfx (pixels 16 + index), when loaded */
    Image objm_ami, miscm_ami;     /* their masks ObjMask/MiscMask (1 = drawn) */
    Image closeup_ami;             /* Amiga Closeup.gfx: 4 close-ups of 144x76 (keypad, tunnel, terminal, lift) */
    int press_btn; float press_t;  /* Amiga: big button shown pressed (VX2 0x17FFC) */
    int ami;                       /* Amiga style active (mirrors Game.style) */
    Image chips[20];               /* circuit chips from DS:0x2FB8 (13 + 7 damaged variants) */
    uint8_t panel[4][LM_H][LM_W];  /* left monitor: 1 plotter background, 2 disk menu, 3 circuit board */
    Hotspot hs[MAX_HOTSPOTS];
    int nhs;
    int lmode;                     /* left monitor: 0 off, 1 plotter, 2 disk menu, 3 circuit board */
    int weapon_on, paused;
    int sel;                       /* selected object (hotspot 17..26 holding box, 53 floor), -1 none */
    int prompt;                    /* YES/NO question: 0 none, 1 load, 2 save, 3 quit, 4 turbolift,
                                      5 shuttle, 6 power room, 7 repair room, 8 security room */
    int view_mode;                 /* right monitor: 0 3D view, 1 turbolift floor panel, 2 scrolling text
                                      (communication / terminal), 3 storage keypad, 4 storage cubicles */
    char text[32][24];             /* text lines of a room (0x01148), without the END mark */
    int text_n, text_fg, text_bg;
    int text_once;                 /* UPLOADING ... (mission state 3): typed once, the end sequence follows */
    int text_done;                 /* lines typed so far, over all rounds (ui_text_line) */
    char keypad[6];                /* digits typed on the storage room keypad */
    int lift_sel;                  /* turbolift panel: highlighted floor button 0..4 */
    float comm_t;                  /* time in the line that is being typed */
    float shot_t, shot_x, shot_y;  /* laser shot (0x0B5E8): time left, aim point -1..1 in the view */
    float blast_t, blast_scale;    /* hit explosion (0x05EAC) */
    float flash_t;                 /* screen flash (mines, 0x0C8A2) */
    int flash_col;
    int blast_kind;
    float scan_t;                  /* scanner light */
    char msg[32];                  /* message display: 30 chars, rises in 5 steps */
    int msg_col, msg_step;
    float msg_t;
    float ptr_x, ptr_y;            /* pointer in 320x200 coordinates */
    int pad_pointer;               /* (unused since the cockpit mode; kept for the save layout) */
    int pad_nav;                   /* gamepad cockpit mode: D-pad/left stick step through the elements, A/X/B */
    int nav_x0, nav_y0, nav_x1, nav_y1;   /* rectangle of the selected element (blinking frame) */
    Image bg_ami;                  /* the Amiga cockpit (Panel.gfx), pixels 16 + index */
    int door_kind, door_dir;       /* turbolift/shuttle door 0x05490: kind 0 shuttle, 1 lift (-1 none), +1 opens */
    float door_t;
    int hold_arrow;                /* movement button held with the pointer (-1 none, 0..3) */
    float answer_t;                /* just answered a question: the YES box is the compass box again */
    int prompt_was;                /* cockpit mode: a new question puts the pointer on YES */
    char later[5][32];             /* messages shown one after the other (computer room 0x0FB6A) */
    int later_n; float later_t;
} Ui;

/* ---- game state ---- */
#define GAUGE_MAX 131           /* energy / damage gauges are 131 px long; the original counts in px */
typedef struct {
    float x, y, a;          /* position (cells), heading (radians, 0 = east) */
    float energy, damage;   /* 0..GAUGE_MAX (DS:0x9D78, DS:0xA3A0) */
    float weapon_temp;      /* DS:0x9A9A 0..31, +4 per shot, > 25 = WEAPON MALFUNCTION */
    int   shield;           /* shield strength DS:0xA458 0..31 */
    float fire_cd;
    float bob;
} Player;

typedef struct {
    char datadir[512];
    int floor;              /* 0..24 = building*5 + floor (DS:0xA3E2) */
    Maze maze;
    Floor fl;               /* state of the current floor */
    Maze  saved_maze[NUM_FLOORS];   /* = MAZE<n>.WK of the original (kept in memory for now) */
    Floor saved_fl[NUM_FLOORS];
    uint8_t visited[NUM_FLOORS];
    unsigned seed;          /* game seed (15 bit, like randomize 0x01ED6) */
    int inv[10];            /* holding boxes DS:0x9D7C (item codes) */
    int chip[13];           /* circuit board DS:0x9AA0: 0 empty, 1 working, 2 damaged */
    int weapon_level;       /* DS:0xA3DA (1..6, table 1775:0086) */
    int shield_level;       /* DS:0x8E14 (1..6, table 1775:00A8) */
    int shield_on;          /* DS:0x9D6C */
    int quit;               /* QUIT WITHOUT SAVING answered YES */
    char floor_msg[25][21]; /* MSGS\\MSG<n>: the communication room text of this floor */
    int floor_msg_n;
    float step_acc;         /* distance walked since the last full step (energy per step) */
    int steps;              /* DS:0xA3CC step counter */
    float denied_t;         /* ACCESS DENIED repeat delay */
    float tick_acc;         /* 18.2 Hz timer ticks (ISR 0x026D8) */
    int c_cool, c_shield, c_attack, c_pursuit;   /* DS:0x6806, 0x6804, 0xA2E6, 0x6800 */
    int atk_pat, atk_pos, atk_wait;              /* running attack sequence 0x06222 (atk_pat = pattern+1) */
    int sway_dir;                                /* DS:0x6B40 */
    int snd_req;                                 /* sound effects requested this frame (bit mask, sound.c) */
    int bumping;                                 /* pushing against a wall (bump sound once) */
    float door_amt[MAZE_H][MAZE_W];              /* port: how far each door has slid open (0..1), visual only */
    int style, have_amiga;                       /* graphics style: 0 DOS, 1 Amiga (F9) */
    int have_amiga_snd, ami_room_playing;        /* Amiga effects loaded; room hum now playing (-1) */
    int have_amiga_intro;                        /* Amiga intro music + programs found */
    uint8_t ami_robot_fx[33], ami_room_fx[9];    /* Amiga: attack sound per robot type, hum per room */
    Image wall_dos[2], wall_ami[2];              /* wall panel, doorway: DOS / Amiga */
    uint8_t noise_dos[256], noise_ami[256];      /* wall noise colours in the original's mix (texel 254) */
    const uint8_t *noise_lut;
    Image objs_ami3d, guards_ami[33];            /* Amiga: floor icons (black clear), robot frames */
    int amiga_chips[13][7];                      /* Amiga circuit board: dst x,y, src x, src y ok/damaged, w, h */
    Image blast_ami;                             /* Amiga explosion: Robot3 index 12, 3 frames 32x34 */
    Image room_ami[12][12];                      /* Amiga room pictures (Animations): [type-4][frame], 64x38 */
    int room_ami_n[12];                          /* frames per room (frame 0 = picture, the loop runs 1..n-1) */
    Image door_ami[2][16];                       /* Amiga shuttle / turbolift doors opening over the room picture */
    int door_ami_n[2];
    int gyro_phase, gyro_turns;                  /* gyroscope trap 0x0EBE8: 1 spinning, 2 sliding backward */
    float gyro_t;
    int cool_n, recharge_n, recharge_cost;        /* DS:0x8E0E, 0xEB28, 0x6DF2 */
    int freeze;             /* DS:0xA2A4: robots frozen (RF FREEZER) */
    int engaged;            /* index of the robot next to the Viper (DS:0xA3DC/0xA098), -1 none */
    int sensor;             /* short range sensor colour */
    int use_slot;           /* hotspot of the item being used (17..26 boxes, 53 floor, 100+ cubicles) */
    int pending_slot;       /* item waiting for a YES/NO answer (Krellian sphere, beacon) */
    int last_cx, last_cy;   /* cell of the last frame: traps fire on entering a cell */
    char combo[51][7];      /* DS:0xA2F0 + 7i: combination of storage room i (from COMBINATION notes) */
    int combo_n;            /* DS:0x9CC6: notes used so far (note n = maze n) */
    uint8_t storage_open[NUM_FLOORS];   /* DS:0xA2F6 + 7*maze: force field deactivated */
    char notes[50][2][33];  /* recorder DS:0x8E18 + 64i: two lines per note */
    int note_n, note_cur;   /* DS:0xA3AC, DS:0x9CCE */
    int hdd[5];             /* hard disk sectors DS:0xA6BC: data disks loaded per building colour (max 5) */
    int gar_state;          /* DS:0xA662: +1 Gar (robot type 8) destroyed, +2 data uploaded; 3 = mission done */
    int end_state;          /* DS:0x9AC4: end sequence requested (1 failed, 2 Gar dead but Viper lost, 3 won) */
    float end_t;            /* time since the end was requested */
    char savepath[600];
    Player pl;
    Robot robots[MAX_ROBOTS];
    Effect fx[MAX_FX];
    Image wall_tex, wall_tex_v, room_tex[12], objs, blast, rooms_sheet;
    Image store_tex; uint8_t store_px[64 * 40];     /* the open storage room of this floor with its things (w 0: still closed) */
    Image comp_tex; uint8_t comp_px[64 * 40];       /* the computer room once the disks are uploaded (w 0: not yet) */
    GuardGfx guards[33];
    /* port 1.1, classic view: steps of one cell and quarter turns like the original, the right monitor
     * composed from the original corridor pictures (0x03F1E) instead of the 3D view */
    int classic, classic_changed;
    int style_req;              /* the BLDG# box was clicked: the front end switches DOS/Amiga */
    int hall_page;              /* DS:0x9CD4: HALL1 / HALL2 alternate with every step */
    float cl_rep, cl_mouse;     /* classic: key repeat timer, mouse turn accumulator */
    int cl_act;                 /* the action held (1 fwd, 2 back, 3 left, 4 right) */
    Image hall_dos[2];          /* HALL1 / HALL2 sheets */
    Image hall_ami;             /* Amiga Hall.gfx: two pages side by side (classic view, VX2 0x17B48) */
    int16_t ami_piece[18][5];   /* its piece table (VX2 0x21C94): source offset, first/last word mask, size, words */
    int ami_classic;            /* the table was found */
    float time;
    Ui ui;
    /* screen rectangles of the robots drawn this frame (for aiming at the picture) */
    int spr_n, spr_hit_h;
    struct { int robot; int x0, y0, x1, y1; float depth; int frame, fx, fy, fw, fh; } spr[MAX_ROBOTS];
} Game;

/* input for one frame, already merged from keyboard/mouse/gamepad */
typedef struct {
    float move, strafe;     /* -1..1 */
    float turn;             /* radians this frame (mouse) */
    float turn_rate;        /* -1..1 (stick/keys), scaled by time */
    int fire, use;
    int toggle_map;
    int floor_delta;
    int aim_set;            /* aim_x/aim_y valid (pointer crosshair), else view centre */
    float aim_x, aim_y;     /* -1..1 inside the right monitor */
    int aim_free_y;         /* centre fire (pad trigger, Ctrl): the height is taken from the robot in the column */
} Input;

int  ui_init(Game *g);
void ui_message(Game *g, const char *text, int colour);
void ui_update(Game *g, float dt);
void ui_compose(Game *g, uint32_t *fb);           /* panels into fb (around the 3D view) */
void ui_draw_overlay(Game *g, uint32_t *fb);      /* object on the floor + pointer, over the 3D view */
void ui_answer(Game *g, int yes);                 /* answer a YES/NO prompt */
void ui_lift_choose(Game *g, int floor0);         /* turbolift panel: ride to floor 0..4 */
void ui_pad_nav(Game *g, int dx, int dy);         /* D-pad: pointer to the next clickable thing */
void ui_cockpit_mode(Game *g, int on);            /* gamepad cockpit mode on/off */
void ui_cockpit_sticks(Game *g, float lx, float ly, float rx, float ry, float dt);
void ui_keypad_key(Game *g, int ch);              /* storage keypad: '0'..'9' or '\\r' */
void game_add_note(Game *g, int kind);            /* recorder note: 0 room, 1 combination, 2 object */
int  game_use_item(Game *g, int code);            /* double click: returns what stays in the slot */
int  game_save(Game *g);
int  game_load(Game *g);
int  ui_heading(const Game *g);                   /* 1 N, 2 E, 3 S, 4 W */
int  game_room_type(const Game *g);               /* type of the Viper's cell if it is a room, else 0 */
const Image *game_room_tex(const Game *g, int t);  /* back-wall picture of room type t (Amiga: animated) */
void game_room_activate(Game *g);                 /* click on the room's back wall (0x0F03C) */
void game_room_yes(Game *g, int prompt);          /* a room question answered YES */
int  game_is_lit(const Game *g, int x, int y);
int  game_has_card(const Game *g, int x, int y);   /* door (x,y): access card in a holding box (0x0B35A) */
int  game_door_open(const Game *g, int x, int y);  /* drawn open: Viper in it, or near it with the card */
void game_energy_use(Game *g, int n);               /* 0x0B6FA with its warnings */
void game_plot(Game *g, int cx, int cy, int r);   /* 0x0AA1C: mark cells as plotted */    /* bit 0x800 = unlit unless PHOTON EMITTER (ON) */
void game_change_floor(Game *g, int maze, const char *msg);
int  ui_hotspot_at(const Game *g, int x, int y);   /* index into ui.hs or -1 */
void ui_click(Game *g, int x, int y, int button);  /* button 1 = left, 3 = right (identify) */
void ui_release(Game *g);
void ui_store_picture(Game *g);                     /* before a picture is drawn: the open store with what lies in it, the computer at work */
void ui_cubicle_rect(const Game *g, int i, int r[4]);   /* where cubicle i is on the screen */
int  game_store_here(const Game *g);               /* the Viper faces the cubicles of an open storage room */
void ui_text_start(Game *g, int fg, int bg);       /* communication / terminal room: start typing u->text */
int  ui_in_view(int x, int y);                     /* point inside the right monitor? */
void render_view(Game *g, uint32_t *fb);           /* 3D view into the right monitor */

int  seq_init(const char *datadir);               /* seq.c: intro and end sequences */
void seq_start(int kind);                         /* 0 intro, 1-3 end states (DS:0x9AC4) */
int  seq_update(float dt, int skip, int skip_all, int *result);   /* result: 0 game, 1 new game, 2 quit */
void seq_click(int x, int y);
void seq_answer(int yes);
void seq_draw(uint32_t *fb);

enum { SND_LASER, SND_SHOT, SND_BLAST, SND_DOOR, SND_BUMP, SND_OBJECT, SND_HDD, SND_CLICK,
       SND_SHUTTLE, SND_LIFT, SND_N };
int  snd_open(const char *datadir, int mute);     /* sound.c: PC speaker effects + AdLib music */
void snd_close(void);
void snd_pause(int paused);
void snd_effect(int id);
void snd_energy(int from_px, int n);
void snd_stop_effect(void);
void snd_music_start(void);
void snd_music_stop(void);
void snd_music_toggle(void);
int  snd_music_playing(void);
int  snd_render_wav(const char *datadir, const char *path, float seconds, int effects);
void game_sound(Game *g, int id);                 /* records the request (tests) and plays it */

int  game_init(Game *g, const char *datadir);
int  mission_main(Game *g, const char *datadir, const char *seeds, const char *how, uint32_t *fb);   /* mission.c, test */
void game_load_floor(Game *g, int floor);
void game_update(Game *g, const Input *in, float dt);
void render_frame(Game *g, uint32_t *fb);
void game_message(Game *g, const char *s);

void snd_amiga_data(const int8_t *smp, long len, const uint16_t *off26, const uint16_t *fx260);
void snd_set_style(int amiga);                    /* 1: the Amiga version's sampled effects */
int  snd_amiga_style(void);
void snd_amiga(int id);                           /* Amiga effect 0..51, negative = queued behind the current */
void snd_amiga_stop(int id);
int  snd_render_amiga_wav(const char *path);      /* test */
int  snd_render_amiga_music_wav(const char *path, float seconds);
void snd_amiga_music_set(const int8_t *smp, long len, const uint32_t *seg, int nseg, const int16_t *seq, int nseq);
void snd_amiga_music(int index, int marker, int period, int vol);   /* from sequence entry index (-1 stops) */
int  snd_amiga_music_flag(void);                   /* the marker entry was reached */
uint8_t *amiga_file(const char *path, long *len);  /* a file of the Amiga floppy image (malloc) */
int  amiga_picture(const char *path, Image *img, uint16_t *pal);   /* raw indices 0..31 */
void game_set_classic(Game *g, int on);           /* game.c: classic view on/off (snaps to the cell) */
int  import_data_ok(const char *dir);              /* import.c: the DOS game is in dir */
int  import_is_viper_adf(const char *path);
int  import_from(const char *root, const char *dst, int depth, char *log, size_t loglen);   /* bits 1 DOS, 2 Amiga */
extern int g_seq_amiga;                            /* sequences in the Amiga style */
int  amiga_seq_start(int kind);                    /* seq_amiga.c: the Amiga intro (0); 0 = not available */
int  amiga_seq_update(float dt, int skip, int skip_all, int *result);
void amiga_seq_draw(uint32_t *fb);
void amiga_seq_click(int x, int y);
void amiga_seq_answer(int yes);
void game_asound(Game *g, int id);                /* an Amiga-only effect (nothing in the DOS style) */
int  amiga_load(Game *g);                         /* amiga.c: Amiga graphics from an .adf in the data folder */
void amiga_style(Game *g, int amiga);
void ui_set_background(Game *g);

#endif
