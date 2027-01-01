/* Day of the Viper 3D – Android front end (NativeActivity, no Java, no SDL).
 * The game core (game/ui/render/seq/sound) is the same as on the PC; this file replaces main.c:
 * EGL + GLES2 shows the 1280x800 frame letterboxed, input comes from the gamepad and the touchscreen,
 * sound.c plays through AAudio.
 *   Gamepad: two modes as on the PC. Action: left stick walk/strafe, right stick turn, RT fire, A use,
 *            B weapon, X scanner, Y plotter, Select disk menu, Start pause. Cockpit (LB or D-pad): D-pad /
 *            left stick step through the cockpit elements (blinking frame), right stick free pointer,
 *            A click, X name, RT fires at the pointer in the right monitor, B or LB back to action.
 *            Left stick click (or tap the BLDG# box) DOS/Amiga style, right stick click (or tap the compass
 *            box) classic view.
 *   Touch:   the original cockpit is the interface: tap any button or box (the arrows walk while held),
 *            swipe inside the right monitor to turn, tap there to fire (weapon on) or to use a room,
 *            a second finger identifies what the first one touches (= right click).
 * Data: the player's own copy of the game. Without data the app shows a setup screen, asks for "All files
 * access", searches Download, Documents and the storage root for the game folder, a ZIP of it and the Amiga
 * floppy image, and imports them into <app external files>/data. Saves in the app's own files. */
#include <android_native_app_glue.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/window.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <jni.h>
#include "../../src/viper.h"
#include "../../src/font5x7.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "viper3d", __VA_ARGS__)

static uint32_t fb[SCR_W * SCR_H];
static Game game;
static char datadir[512], savepath[600];
static int setup_mode, setup_tap;              /* no game data yet: setup screen */

/* ------------------------------------------------------------------ display */
static EGLDisplay dpy = EGL_NO_DISPLAY;
static EGLSurface surf = EGL_NO_SURFACE;
static EGLContext ctx = EGL_NO_CONTEXT;
static GLuint prog, tex, vbo;
static int win_w, win_h, vx, vy, vw, vh;          /* letterboxed 16:10 viewport */

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

static int gl_init(ANativeWindow *w)
{
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(dpy, NULL, NULL);
    const EGLint attr[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, attr, &cfg, 1, &n) || n < 1) return 0;
    surf = eglCreateWindowSurface(dpy, cfg, w, NULL);
    const EGLint cattr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, cattr);
    if (!eglMakeCurrent(dpy, surf, surf, ctx)) return 0;
    eglSwapInterval(dpy, 1);
    eglQuerySurface(dpy, surf, EGL_WIDTH, &win_w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &win_h);
    if ((float)win_w / win_h > 1.6f) { vh = win_h; vw = win_h * 16 / 10; } else { vw = win_w; vh = win_w * 10 / 16; }
    vx = (win_w - vw) / 2; vy = (win_h - vh) / 2;

    const char *vs = "attribute vec2 p; varying vec2 t;"
                     "void main(){ t = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); gl_Position = vec4(p, 0.0, 1.0); }";
    const char *fs = "precision mediump float; varying vec2 t; uniform sampler2D s;"
                     "void main(){ vec4 c = texture2D(s, t); gl_FragColor = vec4(c.b, c.g, c.r, 1.0); }";
    prog = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, fs));
    glBindAttribLocation(prog, 0, "p");
    glLinkProgram(prog);
    glUseProgram(prog);
    static const float quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, SCR_W, SCR_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    LOG("window %dx%d, view %d,%d %dx%d", win_w, win_h, vx, vy, vw, vh);
    return 1;
}

static void gl_term(void)
{
    if (dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (ctx != EGL_NO_CONTEXT) eglDestroyContext(dpy, ctx);
        if (surf != EGL_NO_SURFACE) eglDestroySurface(dpy, surf);
        eglTerminate(dpy);
    }
    dpy = EGL_NO_DISPLAY; surf = EGL_NO_SURFACE; ctx = EGL_NO_CONTEXT;
}

static void present(void)
{
    glViewport(0, 0, win_w, win_h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(vx, vy, vw, vh);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCR_W, SCR_H, GL_RGBA, GL_UNSIGNED_BYTE, fb);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    eglSwapBuffers(dpy, surf);
}

/* ------------------------------------------------------------------ input state */
enum { PB_A, PB_B, PB_X, PB_Y, PB_LB, PB_RB, PB_START, PB_SELECT, PB_UP, PB_DOWN, PB_LEFT, PB_RIGHT, PB_L3, PB_R3, PB_N };
static float ax_lx, ax_ly, ax_rx, ax_ry, ax_rt, ax_hx, ax_hy;
static int in_seq;                       /* intro / end sequence running */
static int seq_skip, seq_skip_all;
static int lmb_fire;                     /* 1 tap fire this frame, 2 pad pointer, 3 centre */
static int tap_fire, tap_x, tap_y;
static float turn_acc;
static int use_req, map_req;
/* touch */
static int t_down, t_id, t_inview, t_drag, t_second;
static float t_x0, t_y0, t_lx, t_ly;

static float dead(float v) { return fabsf(v) < 0.18f ? 0 : (v - (v > 0 ? 0.18f : -0.18f)) / 0.82f; }

static void to_ui(float sx, float sy, float *ux, float *uy)
{
    *ux = (sx - vx) / vw * ORIG_W;
    *uy = (sy - vy) / vh * ORIG_H;
    if (*ux < 0) *ux = 0;
    if (*uy < 0) *uy = 0;
    if (*ux > ORIG_W - 1) *ux = ORIG_W - 1;
    if (*uy > ORIG_H - 1) *uy = ORIG_H - 1;
}

static void click_hs(Game *g, int i)
{
    ui_click(g, (g->ui.hs[i].x0 + g->ui.hs[i].x1) / 2, (g->ui.hs[i].y0 + g->ui.hs[i].y1) / 2, 1);
}

static char cfgpath[600];
static int style_amiga;                 /* DOS/Amiga graphics and sound, remembered in viper3d.cfg */
static int classic_view;                /* port 1.1: classic view (right stick click, heading box), remembered */
static void cfg_save(void)
{
    FILE *f = fopen(cfgpath, "w");
    if (f) { fprintf(f, "style=%d\nclassic=%d\n", style_amiga, classic_view); fclose(f); }
}
static void style_apply(Game *g, int toggle)
{
    if (toggle) {
        if (!g->have_amiga) { ui_message(g, "NO AMIGA DISK IMAGE IN THE DATA FOLDER", 0xD); return; }
        style_amiga = !style_amiga;
        cfg_save();
        ui_message(g, style_amiga ? "AMIGA GRAPHICS AND SOUND" : "DOS GRAPHICS AND SOUND", 7);
    }
    amiga_style(g, style_amiga);
    game_set_classic(g, classic_view);
}

static void pad_button(Game *g, int b, int down)
{
    Ui *u = &g->ui;
    if (b == PB_L3) { if (down && !in_seq) style_apply(g, 1); return; }   /* left stick click: DOS/Amiga */
    if (b == PB_R3) {                                                      /* right stick click: classic view */
        if (down && !in_seq) {
            game_set_classic(g, !g->classic); g->classic_changed = 1;
            ui_message(g, g->classic ? "CLASSIC VIEW: STEPS AND ORIGINAL PICTURES" : "3D VIEW", 7);
        }
        return;
    }
    if (in_seq) {
        if (!down) return;
        if (b == PB_A) { seq_answer(1); seq_skip = 1; }
        else if (b == PB_B) { seq_answer(0); seq_skip = 1; }
        else if (b == PB_START) seq_skip_all = 1;
        else if (b == PB_SELECT) snd_music_toggle();
        return;
    }
    if (!down) { if (b == PB_A) ui_release(g); return; }
    if (u->prompt) {            /* YES/NO question: A = yes (cockpit mode: the framed box), B = no */
        if (b == PB_A) { if (u->pad_nav) ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 1); else ui_answer(g, 1); }
        else if (b == PB_B) ui_answer(g, 0);
        else if (b == PB_UP || b == PB_DOWN || b == PB_LEFT || b == PB_RIGHT) {
            ui_cockpit_mode(g, 1);
            ui_pad_nav(g, (b == PB_RIGHT) - (b == PB_LEFT), (b == PB_DOWN) - (b == PB_UP));
        }
        return;
    }
    int dpad = b == PB_UP || b == PB_DOWN || b == PB_LEFT || b == PB_RIGHT;
    int panel = u->view_mode == 3 || u->view_mode == 4;      /* keypad, cubicles: clicks */
    if (u->view_mode == 1 && !u->pad_nav) {                   /* turbolift: D-pad chooses, A rides */
        if (b == PB_UP && u->lift_sel > 0) { u->lift_sel--; return; }
        if (b == PB_DOWN && u->lift_sel < 4) { u->lift_sel++; return; }
        if (b == PB_A) { ui_lift_choose(g, u->lift_sel); return; }
        if (b == PB_B) { u->view_mode = 0; return; }
    }
    if (b == PB_LB) { ui_cockpit_mode(g, !u->pad_nav); return; }
    if (dpad) {                                               /* cockpit mode: next element */
        ui_cockpit_mode(g, 1);
        ui_pad_nav(g, (b == PB_RIGHT) - (b == PB_LEFT), (b == PB_DOWN) - (b == PB_UP));
        return;
    }
    if (u->pad_nav || panel) {                                /* cockpit mode: A click, X name, B back */
        if (b == PB_A) { ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 1); return; }
        if (b == PB_X) { ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 3); return; }
        if (b == PB_B) { if (panel) u->view_mode = 0; ui_cockpit_mode(g, 0); return; }
    }
    switch (b) {                                              /* action mode */
    case PB_A: use_req = 1; break;
    case PB_B: click_hs(g, 4); break;                     /* weapon */
    case PB_Y: map_req = 1; break;
    case PB_X: click_hs(g, 7); break;                     /* scanner */
    case PB_SELECT: click_hs(g, 8); break;                /* disk menu */
    case PB_START: click_hs(g, 51); break;                /* pause */
    }
}

static int keymap(int32_t kc)
{
    switch (kc) {
    case AKEYCODE_BUTTON_A: return PB_A;
    case AKEYCODE_BUTTON_B: return PB_B;
    case AKEYCODE_BUTTON_X: return PB_X;
    case AKEYCODE_BUTTON_Y: return PB_Y;
    case AKEYCODE_BUTTON_L1: return PB_LB;
    case AKEYCODE_BUTTON_R1: return PB_RB;
    case AKEYCODE_BUTTON_START: return PB_START;
    case AKEYCODE_BUTTON_SELECT: return PB_SELECT;
    case AKEYCODE_DPAD_UP: return PB_UP;
    case AKEYCODE_DPAD_DOWN: return PB_DOWN;
    case AKEYCODE_DPAD_LEFT: return PB_LEFT;
    case AKEYCODE_DPAD_RIGHT: return PB_RIGHT;
    case AKEYCODE_BUTTON_THUMBL: return PB_L3;
    case AKEYCODE_BUTTON_THUMBR: return PB_R3;
    }
    return -1;
}

static int32_t on_input(struct android_app *app, AInputEvent *ev)
{
    Game *g = &game;
    Ui *u = &g->ui;
    int32_t type = AInputEvent_getType(ev), src = AInputEvent_getSource(ev);
    if (setup_mode) {
        if (type == AINPUT_EVENT_TYPE_MOTION && (AMotionEvent_getAction(ev) & AMOTION_EVENT_ACTION_MASK) == AMOTION_EVENT_ACTION_UP
            && !(src & AINPUT_SOURCE_CLASS_JOYSTICK)) setup_tap = 1;
        if (type == AINPUT_EVENT_TYPE_KEY && AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_UP) {
            int32_t kc = AKeyEvent_getKeyCode(ev);
            if (kc == AKEYCODE_BUTTON_A || kc == AKEYCODE_DPAD_CENTER || kc == AKEYCODE_ENTER) setup_tap = 1;
            if (kc == AKEYCODE_BACK || kc == AKEYCODE_BUTTON_B) return 0;
        }
        return 1;
    }
    int pad = (src & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
              (src & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK ||
              (src & AINPUT_SOURCE_DPAD) == AINPUT_SOURCE_DPAD;
    if (type == AINPUT_EVENT_TYPE_KEY) {
        int32_t kc = AKeyEvent_getKeyCode(ev), act = AKeyEvent_getAction(ev);
        if (act == AKEY_EVENT_ACTION_MULTIPLE) return 1;
        if (AKeyEvent_getRepeatCount(ev) > 0) return 1;
        int down = act == AKEY_EVENT_ACTION_DOWN;
        if (kc == AKEYCODE_BACK) {
            if (pad) { pad_button(g, PB_B, down); return 1; }
            if (!down) return 1;
            if (in_seq) { seq_skip_all = 1; return 1; }
            if (u->prompt) ui_answer(g, 0);
            else { u->prompt = 3; ui_message(g, exe_str(EXE_DS + 0x6D7C), 7); }   /* QUIT WITHOUT SAVING? */
            return 1;
        }
        int b = keymap(kc);
        if (b < 0) return 0;
        pad_button(g, b, down);
        return 1;
    }
    if (type != AINPUT_EVENT_TYPE_MOTION) return 0;
    if (pad && (src & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        ax_lx = dead(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_X, 0));
        ax_ly = dead(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Y, 0));
        ax_rx = dead(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Z, 0));
        ax_ry = dead(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RZ, 0));
        float rt = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RTRIGGER, 0);
        float gas = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_GAS, 0);
        ax_rt = rt > gas ? rt : gas;
        float hx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_HAT_X, 0);
        float hy = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_HAT_Y, 0);
        if (hy < -0.5f && ax_hy >= -0.5f) pad_button(g, PB_UP, 1);
        if (hy > 0.5f && ax_hy <= 0.5f) pad_button(g, PB_DOWN, 1);
        if (hx < -0.5f && ax_hx >= -0.5f) pad_button(g, PB_LEFT, 1);
        if (hx > 0.5f && ax_hx <= 0.5f) pad_button(g, PB_RIGHT, 1);
        ax_hx = hx; ax_hy = hy;
        return 1;
    }
    /* touchscreen */
    int32_t act = AMotionEvent_getAction(ev), a = act & AMOTION_EVENT_ACTION_MASK;
    size_t idx = (act & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    float ux, uy;
    if (a == AMOTION_EVENT_ACTION_DOWN) {
        t_down = 1; t_id = AMotionEvent_getPointerId(ev, 0); t_drag = 0; t_second = 0;
        t_x0 = t_lx = AMotionEvent_getX(ev, 0); t_y0 = t_ly = AMotionEvent_getY(ev, 0);
        to_ui(t_x0, t_y0, &ux, &uy);
        if (in_seq) { seq_click((int)ux, (int)uy); seq_skip = 1; return 1; }
        u->ptr_x = ux; u->ptr_y = uy;
        t_inview = ui_in_view((int)ux, (int)uy) && !u->prompt && !u->view_mode;
        if (!t_inview) ui_click(g, (int)ux, (int)uy, 1);  /* buttons act at once, the arrows while held */
        return 1;
    }
    if (a == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        if (in_seq) { seq_skip_all = 1; return 1; }
        if (!t_second && t_down) { t_second = 1; ui_release(g); ui_click(g, (int)u->ptr_x, (int)u->ptr_y, 3); }
        (void)idx;
        return 1;
    }
    if (a == AMOTION_EVENT_ACTION_MOVE && t_down && !in_seq) {
        for (size_t i = 0; i < AMotionEvent_getPointerCount(ev); i++) {
            if (AMotionEvent_getPointerId(ev, i) != t_id) continue;
            float x = AMotionEvent_getX(ev, i), y = AMotionEvent_getY(ev, i);
            if (t_inview) {
                if (fabsf(x - t_x0) + fabsf(y - t_y0) > vw * 0.02f) t_drag = 1;
                if (t_drag) turn_acc += (x - t_lx) / vw * 4.0f;     /* a swipe over the view ~ 3/4 turn */
            } else {
                to_ui(x, y, &ux, &uy);
                u->ptr_x = ux; u->ptr_y = uy;
            }
            t_lx = x; t_ly = y;
        }
        return 1;
    }
    if (a == AMOTION_EVENT_ACTION_UP || a == AMOTION_EVENT_ACTION_CANCEL) {
        if (t_down && !in_seq) {
            if (t_inview && !t_drag && !t_second && a == AMOTION_EVENT_ACTION_UP) {
                to_ui(t_x0, t_y0, &ux, &uy);
                if (u->weapon_on && !u->paused && u->sel < 0 && !u->view_mode) { tap_fire = 1; tap_x = (int)ux; tap_y = (int)uy; }
                else { ui_click(g, (int)ux, (int)uy, 1); ui_release(g); }
            } else ui_release(g);
        }
        t_down = 0;
        return 1;
    }
    return 1;
}

/* ------------------------------------------------------------------ frame */
static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void new_game(void)
{
    game_init(&game, datadir);
    snprintf(game.savepath, sizeof game.savepath, "%s", savepath);
    style_apply(&game, 0);
}

static void game_frame(float dt)
{
    Game *g = &game;
    Ui *u = &g->ui;
    if (g->end_state && ((g->end_state < 3 && g->end_t > 2.0f) ||
                         (g->end_state == 3 && (u->text_done >= u->text_n || !u->view_mode)))) {
        if (seq_init(datadir)) { seq_start(g->end_state); in_seq = 1; snd_music_start(); }
        else new_game();
        return;
    }
    Input in = {0};
    in.use = use_req; in.toggle_map = map_req; use_req = map_req = 0;
    in.turn = turn_acc; turn_acc = 0;
    int centre_fire = 0;
    {                                            /* keypad / cubicles: cockpit mode while they are shown */
        static int forced;
        if (u->view_mode == 3 || u->view_mode == 4) { if (!u->pad_nav) { ui_cockpit_mode(g, 1); forced = 1; } }
        else if (forced) { ui_cockpit_mode(g, 0); forced = 0; }
    }
    if (u->pad_nav) ui_cockpit_sticks(g, ax_lx, ax_ly, ax_rx, ax_ry, dt);   /* cockpit mode: sticks select */
    else { in.strafe = ax_lx; in.move = -ax_ly; if (ax_rx) in.turn_rate = ax_rx * 1.4f; }
    if (ax_rt > 0.35f) {
        if (u->view_mode || u->prompt || u->paused) { }           /* an open panel or a question: nothing to shoot at */
        else if (u->pad_nav && ui_in_view((int)u->ptr_x, (int)u->ptr_y)) { if (g->chip[11] == 1) u->weapon_on = 1; lmb_fire = 2; }
        else { ui_cockpit_mode(g, 0); centre_fire = 1; }
    } else if (lmb_fire == 2) lmb_fire = 0;
    if (centre_fire) {
        if (g->chip[11] == 1) u->weapon_on = 1;
        u->ptr_x = VIEW_X0 + VIEW_W / 2.0f; u->ptr_y = VIEW_Y0 + VIEW_H / 2.0f;
        lmb_fire = 3;
    } else if (lmb_fire == 3) lmb_fire = 0;
    if (tap_fire) { u->ptr_x = (float)tap_x; u->ptr_y = (float)tap_y; lmb_fire = 1; }
    if (lmb_fire && u->weapon_on && ui_in_view((int)u->ptr_x, (int)u->ptr_y)) {
        in.fire = 1; in.aim_set = 1;
        in.aim_x = (u->ptr_x - VIEW_X0) / VIEW_W * 2 - 1;
        in.aim_y = (u->ptr_y - VIEW_Y0) / VIEW_H * 2 - 1;
        in.aim_free_y = lmb_fire == 3;
        if (tap_fire) g->pl.fire_cd = 0;
    }
    if (tap_fire) { tap_fire = 0; lmb_fire = 0; }
    game_update(g, &in, dt);
    render_frame(g, fb);
}

static void seq_frame(struct android_app *app, float dt)
{
    int result = 0;
    int going = seq_update(dt, seq_skip, seq_skip_all, &result);
    seq_skip = seq_skip_all = 0;
    seq_draw(fb);
    if (going) return;
    snd_music_stop();
    in_seq = 0;
    if (result == 2) { ANativeActivity_finish(app->activity); return; }
    if (result == 1) new_game();                 /* after an ending: a new game */
}

/* ------------------------------------------------------------------ main */
static int have_window, active;

static void on_cmd(struct android_app *app, int32_t cmd)
{
    switch (cmd) {
    case APP_CMD_INIT_WINDOW: if (app->window && gl_init(app->window)) have_window = 1; break;
    case APP_CMD_TERM_WINDOW: have_window = 0; gl_term(); break;
    case APP_CMD_GAINED_FOCUS: active = 1; snd_pause(0); break;
    case APP_CMD_LOST_FOCUS: active = 0; snd_pause(1); break;
    case APP_CMD_SAVE_STATE: break;
    }
}

static int file_exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

/* ------------------------------------------------------------------ setup: import of the player's game */
static int setup_found_ami;
static char setup_msg[160];
static struct android_app *g_app;

static JNIEnv *jni_env(void)
{
    JNIEnv *env = NULL;
    if ((*g_app->activity->vm)->AttachCurrentThread(g_app->activity->vm, &env, NULL) != 0) return NULL;
    return env;
}
static int jni_clear(JNIEnv *env) { if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return 1; } return 0; }

static int has_file_access(void)
{
    JNIEnv *env = jni_env();
    if (!env) return 0;
    int r = 0;
    if (g_app->activity->sdkVersion >= 30) {
        jclass c = (*env)->FindClass(env, "android/os/Environment");
        jmethodID m = c ? (*env)->GetStaticMethodID(env, c, "isExternalStorageManager", "()Z") : NULL;
        if (m) r = (*env)->CallStaticBooleanMethod(env, c, m);
    } else {
        jclass c = (*env)->GetObjectClass(env, g_app->activity->clazz);
        jmethodID m = (*env)->GetMethodID(env, c, "checkSelfPermission", "(Ljava/lang/String;)I");
        jstring perm = (*env)->NewStringUTF(env, "android.permission.READ_EXTERNAL_STORAGE");
        if (m) r = (*env)->CallIntMethod(env, g_app->activity->clazz, m, perm) == 0;
    }
    jni_clear(env);
    return r;
}

static void ask_file_access(void)
{
    JNIEnv *env = jni_env();
    if (!env) return;
    jobject act = g_app->activity->clazz;
    jclass ac = (*env)->GetObjectClass(env, act);
    if (g_app->activity->sdkVersion >= 30) {
        jclass ic = (*env)->FindClass(env, "android/content/Intent");
        jclass uc = (*env)->FindClass(env, "android/net/Uri");
        jmethodID ictor = (*env)->GetMethodID(env, ic, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
        jmethodID ictor0 = (*env)->GetMethodID(env, ic, "<init>", "(Ljava/lang/String;)V");
        jmethodID parse = (*env)->GetStaticMethodID(env, uc, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
        jmethodID start = (*env)->GetMethodID(env, ac, "startActivity", "(Landroid/content/Intent;)V");
        jobject uri = (*env)->CallStaticObjectMethod(env, uc, parse, (*env)->NewStringUTF(env, "package:org.super7.viper3d"));
        jobject it = (*env)->NewObject(env, ic, ictor,
                                       (*env)->NewStringUTF(env, "android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION"), uri);
        (*env)->CallVoidMethod(env, act, start, it);
        if (jni_clear(env)) {                        /* some devices only know the general list */
            it = (*env)->NewObject(env, ic, ictor0, (*env)->NewStringUTF(env, "android.settings.MANAGE_ALL_FILES_ACCESS_PERMISSION"));
            (*env)->CallVoidMethod(env, act, start, it);
            jni_clear(env);
        }
    } else {
        jmethodID req = (*env)->GetMethodID(env, ac, "requestPermissions", "([Ljava/lang/String;I)V");
        jclass sc = (*env)->FindClass(env, "java/lang/String");
        jobjectArray arr = (*env)->NewObjectArray(env, 1, sc, (*env)->NewStringUTF(env, "android.permission.READ_EXTERNAL_STORAGE"));
        if (req) (*env)->CallVoidMethod(env, act, req, arr, 1);
        jni_clear(env);
    }
}

static void text_at(uint32_t *buf, int x, int y, const char *s, uint32_t col)   /* 320x200 logical, 4x into fb */
{
    for (; *s; s++, x += 6) {
        int c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c < 32 || c > 127) continue;
        for (int r = 0; r < 7; r++)
            for (int k = 0; k < 5; k++)
                if (font5x7[c - 32][r] & (0x10 >> k))
                    for (int yy = 0; yy < 4; yy++)
                        for (int xx = 0; xx < 4; xx++) {
                            int px = (x + k) * 4 + xx, py = (y + r) * 4 + yy;
                            if (px >= 0 && py >= 0 && px < SCR_W && py < SCR_H) buf[py * SCR_W + px] = col;
                        }
    }
}

static void setup_draw(int searching)
{
    for (int i = 0; i < SCR_W * SCR_H; i++) fb[i] = 0x081820;
    const uint32_t hi = 0x40E0E0, tx = 0xD0D0D0, dim = 0x808890, warn = 0xFFB040;
    int y = 14;
    text_at(fb, 12, y, "DAY OF THE VIPER 3D", hi); y += 16;
    text_at(fb, 12, y, "THIS PORT NEEDS YOUR OWN COPY OF THE", tx); y += 10;
    text_at(fb, 12, y, "ORIGINAL DOS GAME (ACCOLADE 1989).", tx); y += 16;
    text_at(fb, 12, y, "1. COPY THE GAME FOLDER (WITH PICS, MAZES,", tx); y += 10;
    text_at(fb, 12, y, "   GUARDS, VIPER.EXE) OR A ZIP OF IT INTO", tx); y += 10;
    text_at(fb, 12, y, "   DOWNLOAD OR DOCUMENTS.", tx); y += 10;
    text_at(fb, 12, y, "   AMIGA STYLE: ALSO THE AMIGA .ADF IMAGE.", dim); y += 14;
    if (!has_file_access()) {
        text_at(fb, 12, y, "2. TAP THE SCREEN (OR PRESS A) AND ALLOW", tx); y += 10;
        text_at(fb, 12, y, "   \"ALL FILES ACCESS\", THEN COME BACK.", tx); y += 14;
    } else {
        text_at(fb, 12, y, "2. TAP THE SCREEN (OR PRESS A) TO SEARCH.", tx); y += 14;
    }
    text_at(fb, 12, y, "THE FILES ARE COPIED INTO THE APP ONCE.", dim); y += 16;
    if (searching) text_at(fb, 12, y, "SEARCHING ...", hi);
    else if (setup_msg[0]) text_at(fb, 12, y, setup_msg, warn);
}

static int start_game(struct android_app *app);

static void setup_search(struct android_app *app)
{
    setup_draw(1);
    present();
    static const char *roots[] = { "/storage/emulated/0/Download", "/storage/emulated/0/Documents", "/storage/emulated/0", NULL };
    static const int depth[] = { 3, 3, 2 };
    int have = 0;
    char log[2048];
    for (int i = 0; roots[i] && (have & 3) != 3; i++) {
        have |= import_from(roots[i], datadir, depth[i], log, sizeof log);
        if (log[0]) LOG("imported from %s:\n%s", roots[i], log);
    }
    setup_found_ami = (have & 2) != 0;
    if ((have & 1) && start_game(app)) { setup_mode = 0; return; }
    snprintf(setup_msg, sizeof setup_msg, (have & 1) ? "GAME FOUND, BUT THE PROGRAM IS AN UNKNOWN VERSION."
                                                     : "NOT FOUND YET. COPY THE FILES, THEN TAP AGAIN.");
}

static int start_game(struct android_app *app)
{
    if (!game_init(&game, datadir)) return 0;
    snprintf(game.savepath, sizeof game.savepath, "%s", savepath);
    char mutefile[600];                              /* tests: a file "mute" next to data/ silences the game */
    const char *ext = app->activity->externalDataPath ? app->activity->externalDataPath : "/sdcard/Documents";
    snprintf(mutefile, sizeof mutefile, "%s/mute", ext);
#ifdef VIPER_MUTE                                    /* test installs (VIPER_PACKAGE) are always silent */
    snd_open(datadir, 1);
#else
    snd_open(datadir, file_exists(mutefile));
#endif
    style_apply(&game, 0);
    if (seq_init(datadir)) { seq_start(0); in_seq = 1; snd_music_start(); }
    return 1;
}

#ifdef VIPER_BUNDLED
/* personal build (VIPER_BUNDLE in build-apk.sh): the player's own game files travel as assets/game.zip and are
 * imported on the first start, so the setup screen and the file access are not needed. Never for distribution. */
static void bundle_import(struct android_app *app)
{
    if (import_data_ok(datadir)) return;
    AAsset *as = AAssetManager_open(app->activity->assetManager, "game.zip", AASSET_MODE_STREAMING);
    if (!as) { LOG("no bundled game.zip"); return; }
    char zip[600], log[2048] = "", buf[16384];
    snprintf(zip, sizeof zip, "%s/game.zip", app->activity->internalDataPath);
    FILE *f = fopen(zip, "wb");
    int n, ok = f != NULL;
    while (ok && (n = AAsset_read(as, buf, sizeof buf)) != 0)
        if (n < 0 || fwrite(buf, 1, n, f) != (size_t)n) ok = 0;
    if (f && fclose(f) != 0) ok = 0;
    AAsset_close(as);
    int have = ok ? import_from(zip, datadir, 0, log, sizeof log) : 0;
    remove(zip);
    LOG("bundled game files: DOS %s, Amiga %s", have & 1 ? "yes" : "NO", have & 2 ? "yes" : "no");
}
#endif

void android_main(struct android_app *app)
{
    g_app = app;
    app->onAppCmd = on_cmd;
    app->onInputEvent = on_input;
    ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_FULLSCREEN | AWINDOW_FLAG_KEEP_SCREEN_ON, 0);
    const char *ext = app->activity->externalDataPath ? app->activity->externalDataPath : "/sdcard/Documents";
    snprintf(datadir, sizeof datadir, "%s/data", ext);
    snprintf(savepath, sizeof savepath, "%s/viper3d.sav", app->activity->internalDataPath);
    snprintf(cfgpath, sizeof cfgpath, "%s/viper3d.cfg", app->activity->internalDataPath);
    { FILE *f = fopen(cfgpath, "r"); if (f) { char line[64]; int v;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "style=%d", &v) == 1) style_amiga = v != 0;
            if (sscanf(line, "classic=%d", &v) == 1) classic_view = v != 0;
        }
        fclose(f); } }
    LOG("data %s, save %s", datadir, savepath);
#ifdef VIPER_BUNDLED
    bundle_import(app);
#endif
    int ok = import_data_ok(datadir) && start_game(app);
    setup_mode = !ok;
    int had_access = 0, searched = 0;
    double last = now_s();
    while (1) {
        int events;
        struct android_poll_source *source;
        while (ALooper_pollOnce((have_window && active) ? 0 : 250, NULL, &events, (void **)&source) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) { snd_close(); gl_term(); return; }
        }
        double t = now_s();
        float dt = (float)(t - last);
        last = t;
        if (dt > 0.05f) dt = 0.05f;
        if (!have_window || !active) continue;
        if (setup_mode) {                            /* no game data yet: setup screen and import */
            int acc = has_file_access();
            if (acc && (!searched || (!had_access && acc))) { searched = 1; setup_search(app); }
            else if (setup_tap) { if (acc) setup_search(app); else ask_file_access(); }
            had_access = acc;
            setup_tap = 0;
            if (setup_mode) { setup_draw(0); present(); }
            else ok = 1;
            continue;
        }
        if (game.classic_changed) { game.classic_changed = 0; classic_view = game.classic; cfg_save(); }
        if (game.style_req) { game.style_req = 0; style_apply(&game, 1); }
        if (in_seq) seq_frame(app, dt);
        else game_frame(dt);
        if (game.quit) { ANativeActivity_finish(app->activity); game.quit = 0; }
        present();
    }
}
