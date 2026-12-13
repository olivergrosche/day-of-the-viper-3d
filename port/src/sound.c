/* sound.c – the original's sound, rebuilt:
 *  - effects: PC-speaker tone lists from the program (DS:0x6F70.., played by the 72.8 Hz timer handler
 *    0x14586: list of [frequency Hz, ticks], 0-terminated, repeated n times, -1 = until stopped) and
 *    single tones (0x1422C: frequency, BIOS ticks of 18.2 Hz). While a list plays new ones are ignored
 *    (DS:0x815A), like in the original.
 *  - music: the game's own sequencer 0x171EE (72.8 Hz, MIDI-like stream in VIPER.MUS) drives the AdLib
 *    sound driver (SOUND.COM, INT 65h: 0x13 NoteOn, 0x14 NoteOff, 0x15 SetVoiceTimbre, percussion mode,
 *    11 voices) with the timbres of ADLIB.DAT. The OPL2 chip is emulated here (own simplified model:
 *    two-operator FM, envelopes, feedback, key scaling, tremolo/vibrato, percussion).
 * Everything is read from the original files at runtime; nothing of the game is stored in the port. */
#include "viper.h"
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#include <pthread.h>
#else
#include <SDL.h>
#endif
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define RATE      44100
#define SEQ_HZ    (1193182.0 / 16384.0)        /* PIT divisor 0x4000 (0x117F6) */
#define LIST_HZ   (1193182.0 / 16383.0)        /* PIT divisor 0x3FFF (0x14654) */
#define BIOS_HZ   (1193182.0 / 65536.0)

#ifdef __ANDROID__
static AAudioStream *stream;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
#else
static SDL_AudioDeviceID dev;
#endif
static int muted = 1;
#ifdef __ANDROID__
static void lock_audio(void) { pthread_mutex_lock(&mtx); }
static void unlock_audio(void) { pthread_mutex_unlock(&mtx); }
#else
static void lock_audio(void) { if (dev) SDL_LockAudioDevice(dev); }
static void unlock_audio(void) { if (dev) SDL_UnlockAudioDevice(dev); }
#endif

/* ------------------------------------------------------------------ PC speaker */
typedef struct { int hz; int samples; } Tone;
static Tone prog[64];
static int prog_n, prog_i, prog_left, prog_repeat, prog_is_list;
static int pending = -1;                 /* list effect requested while another list played */
static double spk_phase;

static void spk_play(int id);
static void spk_load_list(int ds_off, int repeat)
{
    prog_n = 0;
    for (int i = 0; i < 63; i++) {
        int hz = exe_u16(EXE_DS + ds_off + i * 4), t = exe_u16(EXE_DS + ds_off + i * 4 + 2);
        if (hz < 0x12) break;                                   /* 0x145C5: frequency < 18 ends the list */
        prog[prog_n].hz = hz;
        prog[prog_n].samples = (int)(t * RATE / LIST_HZ);
        prog_n++;
    }
    prog_i = 0; prog_left = prog_n ? prog[0].samples : 0;
    prog_repeat = repeat; prog_is_list = 1;
}

static float spk_sample(void)
{
    if (!prog_n) return 0;
    while (prog_left <= 0) {
        if (++prog_i >= prog_n) {
            prog_i = 0;
            if (prog_repeat > 0 && --prog_repeat == 0) {
                prog_n = 0; prog_is_list = 0;
                if (pending >= 0) { int p = pending; pending = -1; spk_play(p); }
                if (!prog_n) return 0;
                continue;
            }
        }
        prog_left = prog[prog_i].samples;
    }
    prog_left--;
    int hz = prog[prog_i].hz;
    if (hz <= 0) return 0;
    spk_phase += (double)hz / RATE;
    spk_phase -= floor(spk_phase);
    return spk_phase < 0.5 ? 0.12f : -0.12f;
}

/* ------------------------------------------------------------------ OPL2 model */
typedef struct {
    int am, vib, eg, ksr, mult, ksl, tl, ar, dr, sl, rr;
    int state;                     /* 0 off, 1 attack, 2 decay, 3 sustain, 4 release */
    double phase;
    float env;                     /* attenuation in dB, 0 = loud, 96 = silent */
    float out1, out2;              /* last two outputs (feedback) */
} Op;
typedef struct { int fnum, block, key, fb, con; } Chan;

static Op op[18];
static Chan ch[9];
static int perc_bits, rhythm = 1;
static double lfo_t;
static unsigned noise = 1;
static const float mult_tab[16] = { 0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15 };
static const int ksl_rom[16] = { 0, 32, 40, 45, 48, 51, 53, 55, 56, 58, 59, 60, 61, 62, 63, 64 };
static const int ch_mod[9] = { 0, 1, 2, 6, 7, 8, 12, 13, 14 };   /* slotMVoice: carrier = mod + 3 */

static int rate_offset(const Op *o, const Chan *c)
{
    int rof = c->block * 2 + ((c->fnum >> 9) & 1);
    return o->ksr ? rof : rof >> 2;
}
static float atk_tab[80], dec_tab[80];
static int tabs_ready;
static void make_tabs(void)
{
    for (int r = 0; r < 80; r++) {
        atk_tab[r] = r >= 60 ? 0 : (float)(2.826 * RATE * pow(2.0, -(r - 4) / 4.0));    /* 2826 ms at rate 4 */
        int d = r > 60 ? 60 : r;
        dec_tab[r] = r < 4 ? 0 : (float)(96.0 / (39.28 * RATE * pow(2.0, -(d - 4) / 4.0)));   /* 96 dB in 39.28 s */
    }
    tabs_ready = 1;
}
static float attack_samples(int rate4) { return atk_tab[rate4 < 0 ? 0 : rate4 > 79 ? 79 : rate4]; }
static float decay_db_per_sample(int rate4) { return dec_tab[rate4 < 0 ? 0 : rate4 > 79 ? 79 : rate4]; }

static void op_key(Op *o, int on)
{
    if (on && (o->state == 0 || o->state == 4)) { o->state = 1; o->phase = 0; }
    else if (!on && o->state && o->state != 4) o->state = 4;
}

static float op_env(Op *o, const Chan *c)
{
    int rof = rate_offset(o, c);
    switch (o->state) {
    case 0: o->env = 96; break;
    case 1: {
        if (!o->ar) break;
        float n = attack_samples(o->ar * 4 + rof);
        if (n <= 1) o->env = 0;
        else o->env -= (o->env + 2.0f) * (3.9f / n);
        if (o->env <= 0.05f) { o->env = 0; o->state = 2; }
        break;
    }
    case 2: {
        float sl = o->sl == 15 ? 93.0f : o->sl * 3.0f;
        o->env += decay_db_per_sample(o->dr ? o->dr * 4 + rof : 0);
        if (o->env >= sl) { o->env = sl; o->state = 3; }
        break;
    }
    case 3:
        if (!o->eg) o->env += decay_db_per_sample(o->rr ? o->rr * 4 + rof : 0);   /* non-sustaining */
        break;
    case 4:
        o->env += decay_db_per_sample(o->rr ? o->rr * 4 + rof : 0);
        break;
    }
    if (o->env >= 96) { o->env = 96; if (o->state >= 3) o->state = 0; }
    float att = o->env + o->tl * 0.75f;
    if (o->ksl) {
        static const int shift[4] = { 8, 1, 2, 0 };
        int k = (ksl_rom[c->fnum >> 6] << 2) - ((8 - c->block) << 5);
        if (k > 0) att += (k >> shift[o->ksl]) * 0.1875f;
    }
    if (o->am) att += (float)((1.0 - cos(lfo_t * 2 * M_PI * 3.7)) * 0.5);
    if (att >= 96) return 0;
    return powf(10.0f, -att / 20.0f);
}

static double op_inc(const Op *o, const Chan *c)
{
    double f = c->fnum * 49716.0 / (double)(1 << (20 - c->block)) * mult_tab[o->mult];
    if (o->vib) f *= 1.0 + 0.00405 * sin(lfo_t * 2 * M_PI * 6.07);
    return f / RATE;
}

static float op_run(Op *o, const Chan *c, double mod)              /* one sample of a sine operator */
{
    float amp = op_env(o, c);
    double p = o->phase + mod;
    o->phase += op_inc(o, c);
    o->phase -= floor(o->phase);
    float v = amp ? (float)sin(2 * M_PI * p) * amp : 0;
    o->out2 = o->out1; o->out1 = v;
    return v;
}

static float chan_run(int n)
{
    Chan *c = &ch[n];
    Op *m = &op[ch_mod[n]], *k = &op[ch_mod[n] + 3];
    double fb = c->fb ? (m->out1 + m->out2) * 4.0 / (double)(1 << (9 - c->fb)) : 0;
    float mv = op_run(m, c, fb);
    float cv = op_run(k, c, c->con ? 0 : mv * 4.0);
    return c->con ? mv + cv : cv;
}

static float opl_sample(void)
{
    lfo_t += 1.0 / RATE;
    noise = noise * 1103515245u + 12345u;
    float nz = (noise >> 16) & 1 ? 1.0f : -1.0f;
    float s = 0;
    int melodic = rhythm ? 6 : 9;
    for (int i = 0; i < melodic; i++) s += chan_run(i);
    if (rhythm) {
        s += chan_run(6);                                           /* bass drum: two operators */
        Op *hh = &op[13], *sd = &op[16], *tt = &op[14], *cy = &op[17];
        float a;
        a = op_env(tt, &ch[8]);                                     /* tom: one sine operator */
        tt->phase += op_inc(tt, &ch[8]); tt->phase -= floor(tt->phase);
        s += (float)sin(2 * M_PI * tt->phase) * a;
        hh->phase += op_inc(hh, &ch[7]); hh->phase -= floor(hh->phase);
        cy->phase += op_inc(cy, &ch[8]); cy->phase -= floor(cy->phase);
        float metal = (((int)(hh->phase * 16) ^ (int)(cy->phase * 16)) & 1) ? 1.0f : -1.0f;
        a = op_env(sd, &ch[7]);                                     /* snare: tone + noise */
        sd->phase += op_inc(sd, &ch[7]); sd->phase -= floor(sd->phase);
        s += ((float)sin(2 * M_PI * sd->phase) * 0.5f + nz * 0.5f) * a;
        a = op_env(hh, &ch[7]);                                     /* hi-hat: metallic noise */
        s += metal * nz * a * 0.5f;
        a = op_env(cy, &ch[8]);                                     /* cymbal */
        s += metal * a * 0.5f;
    }
    return s * 0.22f;
}

/* ------------------------------------------------- SOUND.COM direct mode (INT 65h) */
static const int fnum_tab[12] = { 343, 363, 385, 408, 432, 458, 485, 514, 544, 577, 611, 647 };
static const int perc_mask[5] = { 0x10, 0x08, 0x04, 0x02, 0x01 };     /* BD SD TT CY HH = voices 6..10 */
static const int perc_slot[5] = { 12, 16, 14, 17, 13 };

static void set_freq(int chan, int pitch, int key)                     /* pitch: semitones, 0 = middle C */
{
    int n = pitch + 48;
    if (n < 0) n = 0;
    if (n > 95) n = 95;
    ch[chan].block = n / 12;
    ch[chan].fnum = fnum_tab[n % 12];
    if (key >= 0) ch[chan].key = key;
}
static void slot_params(int slot, const short *p)          /* 13 AdLib parameters for one operator */
{
    Op *o = &op[slot];
    o->ksl = p[0] & 3; o->mult = p[1] & 15; o->ar = p[3] & 15; o->sl = p[4] & 15; o->eg = p[5] != 0;
    o->dr = p[6] & 15; o->rr = p[7] & 15; o->tl = p[8] & 63; o->am = p[9] != 0; o->vib = p[10] != 0;
    o->ksr = p[11] != 0;
}
static void drv_timbre(int voice, const short *p)           /* 0x15 SetVoiceTimbre: 26 parameters */
{
    int c;
    if (rhythm && voice > 6) {                              /* single-operator drums take op 0's values */
        slot_params(perc_slot[voice - 6], p);
        return;
    }
    c = voice;
    slot_params(ch_mod[c], p);
    slot_params(ch_mod[c] + 3, p + 13);
    ch[c].fb = p[2] & 7;
    ch[c].con = p[12] ? 0 : 1;                              /* AdLib "FM" = 1 -> OPL connection 0 */
}
static void drv_note_on(int voice, int pitch)               /* 0x13 */
{
    if (rhythm && voice >= 6) {
        int k = voice - 6;
        if (voice == 6) set_freq(6, pitch, -1);
        else if (voice == 8) { set_freq(8, pitch, -1); set_freq(7, pitch + 7, -1); }
        if (perc_bits & perc_mask[k]) {                     /* retrigger */
            if (k == 0) { op_key(&op[12], 0); op_key(&op[15], 0); } else op_key(&op[perc_slot[k]], 0);
        }
        perc_bits |= perc_mask[k];
        if (k == 0) { op_key(&op[12], 1); op_key(&op[15], 1); } else op_key(&op[perc_slot[k]], 1);
        return;
    }
    if (voice > 8) return;
    if (ch[voice].key) { op_key(&op[ch_mod[voice]], 0); op_key(&op[ch_mod[voice] + 3], 0); }
    set_freq(voice, pitch, 1);
    op_key(&op[ch_mod[voice]], 1); op_key(&op[ch_mod[voice] + 3], 1);
}
static void drv_note_off(int voice)                         /* 0x14 */
{
    if (rhythm && voice >= 6) {
        int k = voice - 6;
        perc_bits &= ~perc_mask[k];
        if (k == 0) { op_key(&op[12], 0); op_key(&op[15], 0); } else op_key(&op[perc_slot[k]], 0);
        return;
    }
    if (voice > 8) return;
    ch[voice].key = 0;
    op_key(&op[ch_mod[voice]], 0); op_key(&op[ch_mod[voice] + 3], 0);
}

/* ------------------------------------------------------------- sequencer 0x171EE */
static uint8_t *mus, *dat;
static long mus_len, dat_len;
static long mus_pos;
static int mus_on, mus_wanted, mus_status = 0xC0, mus_wait;
static long loop_start[8], loop_ret[8];
static int loop_cnt[8];
static double seq_acc;

static void mus_stop_notes(void)
{
    for (int v = 0; v < 11; v++) drv_note_off(v);
}

static int mb(long p) { return p >= 0 && p < mus_len ? mus[p] : 0xFC; }

static void seq_tick(void)
{
    if (!mus_on || --mus_wait > 0) return;
    for (int guard = 0; guard < 256; guard++) {
        long p = mus_pos;
        int st = mb(p);
        if (st < 0x80) { st = mus_status; p--; }               /* running status */
        mus_status = st;
        if (st == 0xFC) { mus_on = 0; mus_stop_notes(); return; }
        int type = st & 0xF0, chn = st & 15, delta;
        long next;
        if (type == 0x90) {                                     /* note on: note, velocity (0 = off) */
            next = p + 4; delta = mb(p + 3);
            if (chn < 11) { if (mb(p + 2)) drv_note_on(chn, mb(p + 1) - 0x3C); else drv_note_off(chn); }
        } else if (type == 0x80) {                              /* note off (voice) */
            next = p + 2; delta = mb(p + 1);
            if (chn < 11) drv_note_off(chn);
        } else if (type == 0xC0) {                              /* program: timbre = ADLIB.DAT map */
            next = p + 3; delta = mb(p + 2);
            if (chn < 11 && dat) {
                int t = dat[mb(p + 1) & 0x3F], cnt = dat[0x88], sz = dat[0x89];
                if (t < cnt && 0x8A + (t + 1) * sz <= dat_len && sz >= 52) {
                    short prm[26];
                    for (int i = 0; i < 26; i++) prm[i] = (short)(dat[0x8A + t * sz + i * 2] | dat[0x8A + t * sz + i * 2 + 1] << 8);
                    drv_timbre(chn, prm);
                }
            }
        } else if (type == 0xA0) {                              /* loop: id, count (0 = loop start) */
            next = p + 4; delta = mb(p + 3);
            int id = mb(p + 1) & 7, cnt = (signed char)mb(p + 2);
            if (!cnt) loop_start[id] = next;
            else if (loop_cnt[id] == 0) {
                if (loop_start[id]) { loop_cnt[id] = cnt; loop_ret[id] = next; next = loop_start[id]; loop_cnt[id]--; }
            } else {
                if (loop_cnt[id] != 1) next = loop_start[id];
                loop_cnt[id]--;
            }
        } else if (type == 0xD0) {                              /* jump to the end of loop id */
            next = p + 3; delta = mb(p + 2);
            int id = mb(p + 1) & 7;
            if (loop_ret[id]) next = loop_ret[id];
        } else { mus_on = 0; mus_stop_notes(); return; }
        if (delta & 0x80) { delta = ((delta & 0x7F) << 7) | (mb(next) & 0x7F); next++; }
        mus_pos = next;
        if (delta) { mus_wait = delta; return; }
    }
}

/* ------------------------------------------------------------------ Amiga (Paula)
 * The Amiga version's effects (VX2 0x20174): 52 records of (volume 0..64, period, channel rule, cycles,
 * sample) at 0x23FC0, 25 signed 8-bit samples in sound/VSounds (offsets at 0x23F8C). Channel rule 0/8:
 * channel 0, 1..3: channels 1..3 in turn, 5/6: channel 1/2. A positive effect number aborts what the
 * channel plays (ADCMD_FINISH) and starts at once; a negative one is queued behind it (CMD_WRITE only).
 * Cycles 0 = loop until stopped. Rate = PAL clock 3546895 / period, zero-order hold like the chip. */
#define PAULA_CLOCK 3546895.0
static int8_t *ami_smp;
static long ami_len;
static uint16_t ami_off[26], ami_fx[52][5];
static int ami_on;                              /* style: 1 = Amiga effects instead of the PC speaker */
typedef struct { int fx, cycles; long pos_i; double pos, step; int q[8], qn; } PChan;
static PChan pch[4];
static int ami_rr, ami_last[52];
static float ami_lp;

static void pch_start(PChan *c, int fx)
{
    int smp = ami_fx[fx][4];
    if (smp >= 25 || ami_off[smp + 1] > ami_len || !ami_fx[fx][1]) { c->fx = -1; return; }
    c->fx = fx; c->pos = 0; c->cycles = ami_fx[fx][3];
    c->step = PAULA_CLOCK / ami_fx[fx][1] / RATE;
}

static float ami_sample(void)
{
    float s = 0;
    for (int k = 0; k < 4; k++) {
        PChan *c = &pch[k];
        if (c->fx < 0) continue;
        const uint16_t *f = ami_fx[c->fx];
        long a = ami_off[f[4]], n = ami_off[f[4] + 1] - a;
        long i = (long)c->pos;
        if (i >= n) {
            c->pos -= n; i = (long)c->pos;
            if (c->cycles > 0 && --c->cycles == 0) {                  /* done: the next queued effect */
                if (c->qn) { int nx = c->q[0]; memmove(c->q, c->q + 1, --c->qn * sizeof(int)); pch_start(c, nx); }
                else c->fx = -1;
                continue;
            }
        }
        s += ami_smp[a + i] * (f[0] / 64.0f) / 128.0f * 0.45f;
        c->pos += c->step;
    }
    ami_lp += (s - ami_lp) * 0.45f;                                   /* the Amiga's output filter (~5 kHz) */
    return ami_lp;
}

void snd_amiga_data(const int8_t *smp, long len, const uint16_t *off26, const uint16_t *fx260)
{
    lock_audio();
    free(ami_smp);
    ami_smp = malloc(len);
    if (ami_smp) { memcpy(ami_smp, smp, len); ami_len = len; }
    memcpy(ami_off, off26, sizeof ami_off);
    memcpy(ami_fx, fx260, sizeof ami_fx);
    for (int k = 0; k < 4; k++) pch[k].fx = -1;
    unlock_audio();
}

void snd_set_style(int amiga)
{
    lock_audio();
    ami_on = amiga && ami_smp;
    for (int k = 0; k < 4; k++) { pch[k].fx = -1; pch[k].qn = 0; }
    prog_n = 0; prog_is_list = 0; pending = -1;
    unlock_audio();
}

int snd_amiga_style(void) { return ami_on; }

void snd_amiga(int id)                          /* VX2 0x20174 */
{
    int queue = id < 0, fx = queue ? -id : id;
    if (muted || !ami_on || fx >= 52) return;
    lock_audio();
    int rule = ami_fx[fx][2], ch;
    if (rule == 0 || rule == 8) ch = 0;
    else if (rule < 4) { ami_rr = ami_rr % 3 + 1; ch = ami_rr; }
    else ch = rule - 4;
    if (ch > 3) ch = 3;
    PChan *c = &pch[ch];
    ami_last[fx] = ch;
    if (!queue || c->fx < 0) { c->qn = 0; pch_start(c, fx); }
    else if (c->qn < 8) c->q[c->qn++] = fx;
    unlock_audio();
}

void snd_amiga_stop(int id)                     /* VX2 0x2026c: the channel that plays this effect */
{
    if (id < 0) id = -id;
    if (!ami_on || id >= 52) return;
    lock_audio();
    PChan *c = &pch[ami_last[id]];
    if (c->fx == id) { c->fx = -1; c->qn = 0; }
    unlock_audio();
}

/* Amiga intro/ending music (IX2 0x123FC, EX2 0x11238, WX2 0x11658): pieces of a sample file played back
 * to back on channels 0+1; the sequence holds piece numbers, a negative word jumps back that many bytes;
 * when the entry at the marker is fetched (at the start of the piece before it) a flag is set. Period and
 * volume are those of the program (447 = 7935 Hz; WX2 also 1192 and 1588, volume 10 or 64). */
static int8_t *am_smp;
static long am_len;
static uint32_t am_seg[16];
static int am_nseg;
static int16_t am_seq[64];
static int am_seq_n, am_on, am_ptr, am_marker, am_flag, am_cur, am_next, am_vol = 64;
static double am_pos, am_step;

static int am_fetch(void)
{
    if (am_ptr < 0 || am_ptr >= am_seq_n) return -1;
    int v = am_seq[am_ptr];
    if (v < 0) { am_ptr += v / 2; if (am_ptr < 0 || am_ptr >= am_seq_n) return -1; v = am_seq[am_ptr]; }
    if (am_ptr == am_marker) { am_flag = 1; am_marker = -1; }
    am_ptr++;
    return v >= 0 && v < am_nseg ? v : -1;
}

static float am_sample(void)
{
    if (!am_on || am_cur < 0) return 0;
    long a = am_seg[am_cur], n = am_seg[am_cur + 1] - a;
    long i = (long)am_pos;
    if (i >= n) {                                         /* next piece; the one after it is fetched now */
        am_pos -= n; am_cur = am_next; am_next = am_fetch();
        if (am_cur < 0) { am_on = 0; return 0; }
        a = am_seg[am_cur]; n = am_seg[am_cur + 1] - a; i = (long)am_pos;
        if (i >= n) return 0;
    }
    am_pos += am_step;
    return am_smp[a + i] / 128.0f * 0.55f * am_vol / 64.0f;
}

void snd_amiga_music_set(const int8_t *smp, long len, const uint32_t *seg, int nseg, const int16_t *seq, int nseq)
{
    lock_audio();
    am_on = 0;
    free(am_smp);
    am_smp = malloc(len ? len : 1);
    if (am_smp) { memcpy(am_smp, smp, len); am_len = len; }
    am_nseg = nseg < 15 ? nseg : 15;
    memcpy(am_seg, seg, (am_nseg + 1) * sizeof(uint32_t));
    for (int i = 0; i <= am_nseg; i++) if (am_seg[i] > (uint32_t)len) am_seg[i] = (uint32_t)len;
    am_seq_n = nseq < 64 ? nseq : 64;
    memcpy(am_seq, seq, am_seq_n * sizeof(int16_t));
    unlock_audio();
}

void snd_amiga_music(int index, int marker, int period, int vol)
{
    lock_audio();
    if (index < 0 || !am_smp || muted || period <= 0) am_on = 0;
    else {
        am_ptr = index; am_marker = marker; am_flag = 0; am_vol = vol;
        am_step = PAULA_CLOCK / period / RATE;
        am_cur = am_fetch(); am_next = am_fetch(); am_pos = 0; am_on = am_cur >= 0;
    }
    unlock_audio();
}

int snd_amiga_music_flag(void) { return am_flag || !am_on; }

/* ------------------------------------------------------------------ device */
static void mix(int16_t *out, int n)
{
    if (!tabs_ready) make_tabs();
    for (int i = 0; i < n; i++) {
        if (mus_on) {
            seq_acc += SEQ_HZ / RATE;
            while (seq_acc >= 1) { seq_acc -= 1; seq_tick(); }
        }
        float s = (ami_on ? ami_sample() : spk_sample()) + (mus_on || perc_bits ? opl_sample() : 0) + am_sample();
        if (s > 1) s = 1;
        if (s < -1) s = -1;
        out[i] = (int16_t)(s * 32000);
    }
}

#ifdef __ANDROID__
static aaudio_data_callback_result_t aa_callback(AAudioStream *st, void *ud, void *data, int32_t frames)
{
    (void)st; (void)ud;
    pthread_mutex_lock(&mtx);
    mix((int16_t *)data, frames);
    pthread_mutex_unlock(&mtx);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
#else
static void callback(void *ud, Uint8 *data, int len)
{
    (void)ud;
    mix((int16_t *)data, len / 2);
}
#endif

static uint8_t *load(const char *dir, const char *name, long *len)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*len ? *len : 1);
    if (b && fread(b, 1, *len, f) != (size_t)*len) { free(b); b = NULL; }
    fclose(f);
    return b;
}

int snd_open(const char *datadir, int mute)
{
    muted = mute;
    mus = load(datadir, "VIPER.MUS", &mus_len);
    dat = load(datadir, "ADLIB.DAT", &dat_len);
    make_tabs();
    if (mute) return 0;
#ifdef __ANDROID__
    AAudioStreamBuilder *b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) { muted = 1; return 0; }
    AAudioStreamBuilder_setSampleRate(b, RATE);
    AAudioStreamBuilder_setChannelCount(b, 1);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, aa_callback, NULL);
    int ok = AAudioStreamBuilder_openStream(b, &stream) == AAUDIO_OK;
    AAudioStreamBuilder_delete(b);
    if (!ok) { stream = NULL; muted = 1; return 0; }
    AAudioStream_requestStart(stream);
#else
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { muted = 1; return 0; }
    SDL_AudioSpec want = {0}, have;
    want.freq = RATE; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    want.callback = callback;
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!dev) { muted = 1; return 0; }
    SDL_PauseAudioDevice(dev, 0);
#endif
    return 1;
}

void snd_close(void)
{
#ifdef __ANDROID__
    if (stream) { AAudioStream_requestStop(stream); AAudioStream_close(stream); }
    stream = NULL;
#else
    if (dev) SDL_CloseAudioDevice(dev);
    dev = 0;
#endif
    free(mus); free(dat); mus = dat = NULL;
}

void snd_pause(int paused)                     /* app in the background (Android) */
{
#ifdef __ANDROID__
    if (!stream) return;
    if (paused) AAudioStream_requestPause(stream); else AAudioStream_requestStart(stream);
#else
    if (dev) SDL_PauseAudioDevice(dev, paused);
#endif
}

static void lock(void) { lock_audio(); }
static void unlock(void) { unlock_audio(); }

static void spk_play(int id)                   /* audio lock held */
{
    static const int lists[SND_N][2] = {
        [SND_LASER] = { 0x6F70, 6 }, [SND_SHOT] = { 0x6F80, 3 }, [SND_BLAST] = { 0x6F9C, 1 },
        [SND_DOOR] = { 0x7008, 1 }, [SND_SHUTTLE] = { 0x7058, 5 }, [SND_LIFT] = { 0x70A8, 5 },  /* -1 in the original: until the ride ends */
    };
    if (lists[id][0]) {
        if (!prog_is_list || !prog_n) spk_load_list(lists[id][0], lists[id][1]);   /* DS:0x815A */
        else if (id == SND_BLAST || id == SND_DOOR) pending = id;                  /* follows the running one */
    } else if (!prog_is_list || !prog_n) {
        prog_is_list = 0; prog_i = 0; prog_repeat = 1;
        switch (id) {
        case SND_BUMP:  prog[0] = (Tone){ 40, (int)(4 * RATE / BIOS_HZ) }; prog_n = 1; break;   /* 0x0C024 */
        case SND_CLICK: prog[0] = (Tone){ 220, (int)(2 * RATE / BIOS_HZ) }; prog_n = 1; break;  /* 0x0C064 */
        case SND_HDD:   prog[0] = (Tone){ 100, (int)(RATE / BIOS_HZ) }; prog_n = 1; break;      /* 0x0C03C */
        case SND_OBJECT:                                                                         /* 0x0BFF2 */
            prog_n = 0;
            for (int f = 600; f > 100; f -= 100) prog[prog_n++] = (Tone){ f, (int)(RATE / BIOS_HZ) };
            break;
        }
        prog_left = prog_n ? prog[0].samples : 0;
    }
}

void snd_effect(int id)
{
    if (muted || id < 0 || id >= SND_N) return;
    if (ami_on) {                               /* the same events on the Amiga (-1: played elsewhere) */
        static const int8_t amap[SND_N] = { [SND_LASER] = 0x02, [SND_SHOT] = 0x00, [SND_BLAST] = 0x01,
            [SND_DOOR] = 0x12, [SND_BUMP] = 0x10, [SND_OBJECT] = 0x13, [SND_HDD] = 0x1B, [SND_CLICK] = -1,
            [SND_SHUTTLE] = -1, [SND_LIFT] = -1 };
        if (amap[id] >= 0) snd_amiga(amap[id]);
        return;
    }
    lock();
    spk_play(id);
    unlock();
}

void snd_energy(int from_px, int n)            /* 0x0B7B0 / 0x0B956: rising tone while the bar fills */
{
    if (muted || n <= 0 || ami_on) return;      /* (the Amiga version has no such tone) */
    lock();
    if (!prog_is_list || !prog_n) {
        int f = (from_px + 1) / 4 * 22 + 220, k = 0;
        for (int px = from_px + 1; px <= from_px + n && k < 63; px++)
            if (px % 4 == 0 || k == 0) { prog[k++] = (Tone){ f, (int)(0.004 * RATE * 4) }; f += 22; }
        prog_n = k; prog_i = 0; prog_left = k ? prog[0].samples : 0; prog_repeat = 1; prog_is_list = 0;
    }
    unlock();
}

void snd_stop_effect(void)
{
    lock();
    prog_n = 0; prog_is_list = 0;
    unlock();
}

void snd_music_start(void)                     /* 0x11398 */
{
    if (muted || !mus || mus_len < 2 || g_seq_amiga) return;
    lock();
    memset(op, 0, sizeof op);
    memset(ch, 0, sizeof ch);
    for (int i = 0; i < 18; i++) op[i].env = 96;
    perc_bits = 0; rhythm = 1;                 /* 0x1749B: SetMode(1) = percussion mode */
    mus_pos = 1; mus_status = 0xC0; mus_wait = 1; seq_acc = 0;
    memset(loop_start, 0, sizeof loop_start); memset(loop_ret, 0, sizeof loop_ret); memset(loop_cnt, 0, sizeof loop_cnt);
    mus_on = 1; mus_wanted = 1;
    unlock();
}

void snd_music_stop(void)                      /* 0x1143A */
{
    snd_amiga_music(-1, -1, 0, 0);
    lock();
    if (mus_on) mus_stop_notes();
    mus_on = 0; mus_wanted = 0;
    unlock();
}

void snd_music_toggle(void)                    /* Esc in the sequences: 0x16F74 / 0x16FB0 */
{
    if (muted) return;
    lock();
    if (mus_on) { mus_stop_notes(); mus_on = 0; }
    else if (mus_wanted && mb(mus_pos) != 0xFC) { mus_on = 1; mus_wait = 1; }
    unlock();
}

int snd_music_playing(void) { return mus_on; }

/* test: music (and optionally effects) rendered into a WAV file without a sound device */
int snd_render_wav(const char *datadir, const char *path, float seconds, int effects)
{
    if (!mus) { mus = load(datadir, "VIPER.MUS", &mus_len); dat = load(datadir, "ADLIB.DAT", &dat_len); }
    if (!mus || !dat) return -1;
    muted = 0;
    long n = (long)(seconds * RATE);
    int16_t *buf = malloc(n * 2);
    if (!buf) return -1;
    if (effects) {                                    /* every effect in turn, 0.6 s apart */
        for (long i = 0, k = 0; i < n; i += 4096) {
            if (i >= k * (long)(0.6 * RATE) && k < SND_N) { prog_n = 0; snd_effect((int)k); k++; }
            mix(buf + i, (int)(n - i < 4096 ? n - i : 4096));
        }
    } else {
        snd_music_start();
        mix(buf, (int)n);
    }
    long peak = 0, nz = 0;
    double sum = 0;
    for (long i = 0; i < n; i++) { long a = labs((long)buf[i]); if (a > peak) peak = a; if (a > 300) nz++; sum += (double)buf[i] * buf[i]; }
    FILE *f = fopen(path, "wb");
    if (!f) { free(buf); return -1; }
    uint32_t data = (uint32_t)(n * 2), riff = 36 + data, sr = RATE, br = RATE * 2, fmt = 16;
    uint16_t pcm = 1, chn = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&chn, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(buf, 2, n, f);
    fclose(f);
    printf("wrote %s: %.1f s, peak %ld, rms %.0f, audible %.0f%%, music %s\n", path, seconds, peak,
           sqrt(sum / n), 100.0 * nz / n, mus_on ? "still playing" : "ended");
    free(buf);
    return 0;
}

/* test: every Amiga effect in turn (0.9 s apart, loops cut there) into a WAV file; returns the peak */
int snd_render_amiga_wav(const char *path)
{
    if (!ami_smp) return -1;
    int was_muted = muted, was_on = ami_on;
    muted = 0; ami_on = 1;
    long per = (long)(0.9 * RATE), n = per * 52;
    int16_t *buf = malloc(n * 2);
    if (!buf) return -1;
    int peak = 0;
    for (int k = 0; k < 52; k++) {
        for (int c = 0; c < 4; c++) { pch[c].fx = -1; pch[c].qn = 0; }
        snd_amiga(k);
        for (long i = 0; i < per; i++) {
            float v = ami_sample();
            int x = (int)(v * 32000);
            buf[k * per + i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
            if (abs(x) > peak) peak = abs(x);
        }
    }
    FILE *f = fopen(path, "wb");
    if (f) {
        uint32_t sz = (uint32_t)(n * 2), r = RATE, br = RATE * 2;
        fwrite("RIFF", 1, 4, f); uint32_t t = 36 + sz; fwrite(&t, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
        uint32_t fl = 16; uint16_t fmt = 1, chn = 1, ba = 2, bits = 16;
        fwrite(&fl, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&chn, 2, 1, f); fwrite(&r, 4, 1, f);
        fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
        fwrite("data", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite(buf, 2, n, f); fclose(f);
    }
    free(buf);
    muted = was_muted; ami_on = was_on;
    return peak;
}

/* test: the Amiga intro music from entry 0 (mark at 13) into a WAV; prints when the mark was reached */
int snd_render_amiga_music_wav(const char *path, float seconds)
{
    if (!am_smp) return -1;
    int was = muted; muted = 0;
    snd_amiga_music(0, 0xD, 447, 64);
    long n = (long)(seconds * RATE);
    int16_t *buf = malloc(n * 2);
    if (!buf) { muted = was; return -1; }
    int peak = 0; long mark_at = -1;
    for (long i = 0; i < n; i++) {
        float v = am_sample();
        int x = (int)(v * 32000);
        buf[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        if (abs(x) > peak) peak = abs(x);
        if (mark_at < 0 && am_flag) mark_at = i;
    }
    FILE *f = fopen(path, "wb");
    if (f) {
        uint32_t sz = (uint32_t)(n * 2), r = RATE, br = RATE * 2, t = 36 + sz, fl = 16;
        uint16_t fmt = 1, chn = 1, ba = 2, bits = 16;
        fwrite("RIFF", 1, 4, f); fwrite(&t, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
        fwrite(&fl, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&chn, 2, 1, f); fwrite(&r, 4, 1, f);
        fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
        fwrite("data", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite(buf, 2, n, f); fclose(f);
    }
    printf("amiga music: peak %d, mark reached at %.2f s\n", peak, mark_at >= 0 ? mark_at / (double)RATE : -1.0);
    free(buf);
    muted = was;
    am_on = 0;
    return peak;
}
