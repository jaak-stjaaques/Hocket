/* SPDX-License-Identifier: GPL-3.0-only */
/* HOCKET: an FM-1 firmware on Dinghy. Four very different engines that take turns: every note goes to the next one, and in a
 * chord every note is another instrument. The sound: hocket.h.
 *
 *   HOME  TURNS: how many notes in a row STRING, BRASS, VOICE and CHIP get (0: skipped). HOME again: from the first one
 *   EDIT  the four knobs of one engine (SELECT picks it). On EDIT and ENV the keys play only that engine
 *   ENV   that engine's ATTACK, DECAY, SUSTAIN, RELEASE
 *   FX    TONE, RESONATOR, ECHO, HALL, on everything
 *   ARP   PATTERN, RATE, RANGE, GATE. ARP again: on / off
 *   SEQ   STEP, STEPS, TURN, GATE. REC records it (SEL: a rest), PLAY plays it; SEQ held: cleared
 *   LFO   TARGET, RATE, DEPTH, SHAPE. LFO again: on / off
 *   GLO   KEY, SCALE, TEMPO, SPREAD (GLO again: MIDI CH, CONCERT, and how busy the chip is)
 *   SEL   tap: HOLD (the notes go on; tap again to let them go). Hold it: STAY (the turn does not move on)
 *   SELECT  the engine for EDIT and ENV.  ALGORITHM  ORDER.  PRESETS  8 factory sounds, 8 of your own.
 *   SAVE  tap: keep this sound (a USER preset) and start with it. Held on a USER preset: erased
 *
 * The files: hocket.h (the sound; the audio interrupt), scale.h (the scales), this file (the keys, the presets, the
 * pages). platform.c and the kit_*.h are Dinghy's. */
#include <stdint.h>
#define APP_NAME "HOCKET"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'H'
#define BACKUP_TAG1 'K'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "hocket.h"
#include "scale.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

/* how busy the chip is: the time each block took, against the time it lasts. When it gets near the limit the eight voices
 * become six, then four: it never crackles */
static volatile uint32_t load_pub;              /* %, the busiest block of the last second or so */
#define BLOCK_TICKS 139320u                     /* 256 frames, in 24ths of a microsecond */
static void load_watch(uint32_t ticks)
{
    static uint32_t top, blocks, hot;
    if (ticks > top) top = ticks;
    if (ticks > BLOCK_TICKS * 80u / 100u) hot += 4u; else if (hot) hot--;
    if (hot > 40u) { hot = 0; if (nv_now > 4u) load_step(nv_now - 2u); }
    if (++blocks >= 172u) { blocks = 0; load_pub = top * 100u / BLOCK_TICKS; top = 0; }
}

static void app_audio(int32_t *out, uint32_t frames)
{
#ifndef DINGHY_HOST
    uint32_t t0 = fm1_ticks();
#endif
    clock_audio(frames);
    hocket_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
#ifndef DINGHY_HOST
    load_watch(fm1_ticks() - t0);
#else
    (void)load_watch;
#endif
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * How you play, not the sound: the key, the scale... SAVE keeps them. */
#define LONG_MS 700u
#define PUSH_MS 250u                            /* SEL held this long: STAY. EDIT held this long: a random sound */
#define SET_VER 1u
static struct {
    uint8_t ver, ch, key, scale, tempo, start;  /* start: the preset to begin with */
    int8_t octave, concert;                     /* OCT- / OCT+; CONCERT: the whole instrument, in cents */
} set = {SET_VER, 0, 0, 2, 100, 0, 0, 0};

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)set.key;
    tune_seq++;
}
static int32_t step_pitch(int32_t step) { return scale_step_pitch(step) + set.concert * 256 / 100; }
static int32_t lowest_note(void) { return 41 + 12 * set.octave; }   /* F2 (the lowest key), by OCT- / OCT+ */

static int32_t scale_near(int32_t step, int32_t want)   /* the step nearest to WANT (half semitones) above STEP */
{
    if (!want) return step;
    int32_t root = scale_step_pitch(step), best = step, best_d = 1 << 20;
    for (int32_t s = step + 1; s <= step + 36; s++) {
        int32_t d = scale_step_pitch(s) - root - want * 128;
        if (d > 1024) break;
        if (d < 0) d = -d;
        if (d < best_d) { best_d = d; best = s; }
    }
    return best;
}
/* ---------------------------------------------------------------------------------------------- the sound
 * Every setting of a sound is one byte in pat.v[]: the pages and SAVE work on it by number. */
enum {
    PR_TURNS = 0, PR_ORDER = 4, PR_SPREAD,
    PR_EDIT, PR_ENV = PR_EDIT + 16,             /* (four engines x four knobs, twice) */
    PR_TONE = PR_ENV + 16, PR_RESO, PR_ECHO, PR_HALL,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_PATTERN, PR_RATE, PR_RANGE, PR_GATE, PR_ARP_ON,
    NPARAM
};
#define CHIP_K (PR_EDIT + 4 * EN_CHIP)
typedef struct { uint8_t lo, hi, step; } pdef_t;
static pdef_t pdef(uint32_t id)
{
    static const pdef_t tail[] = {{0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
        {0, LFO_TARGETS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, LFO_SHAPES - 1, 1}, {0, 1, 1},
        {0, ARP_PATTERNS - 1, 1}, {0, RATES - 1, 1}, {1, 4, 1}, {10, 100, 5}, {0, 1, 1}};
    if (id < 4u) return (pdef_t){0, 4, 1};
    if (id == PR_ORDER) return (pdef_t){0, ORDERS - 1, 1};
    if (id == CHIP_K) return (pdef_t){0, CHIP_WAVES - 1, 1};
    if (id == CHIP_K + 3) return (pdef_t){0, TRILLS - 1, 1};
    if (id >= PR_TONE) return tail[id - PR_TONE];
    return (pdef_t){0, 100, 2};
}
typedef struct { uint8_t v[NPARAM]; uint8_t pad[64 - NPARAM]; } patch_t;
static patch_t pat;
static uint8_t sel_eng;                         /* the engine on EDIT and ENV */

/* the factory sounds: TURNS, ORDER, SPREAD | STRING: RING BRIGHT PICK DOUBLE | BRASS: BRIGHT SWELL DETUNE BITE |
 * VOICE: VOWEL SIZE BREATH VIBRATO | CHIP: WAVE SLIDE CRUSH TRILL | the four envelopes | FX | LFO | ARP */
#define FACTORY 8u
#define USERS 8u
static const struct { const char *name; uint8_t v[NPARAM]; } factory[FACTORY] = {
    {"HOCKET", {1, 1, 1, 1, OR_FORWARD, 40,
        60, 62, 30, 30,  50, 40, 40, 30,  0, 50, 20, 30,  CW_25, 50, 0, TR_OFF,
        0, 60, 100, 50,  20, 60, 80, 50,  38, 60, 100, 56,  0, 58, 0, 40,
        50, 0, 16, 34,  LT_PITCH, 60, 10, LS_SINE, 0,  AP_UP, 3, 1, 60, 0}},
    {"ORGANUM", {1, 1, 1, 0, OR_PENDULUM, 55,
        90, 40, 80, 50,  28, 70, 60, 10,  75, 60, 36, 24,  CW_TRI, 50, 0, TR_OFF,
        0, 60, 100, 70,  52, 60, 100, 68,  56, 60, 100, 70,  0, 50, 0, 40,
        38, 30, 0, 70,  LT_COLOUR, 24, 34, LS_WALK, 1,  AP_PLAYED, 1, 1, 100, 0}},
    {"ARCADE", {1, 1, 0, 3, OR_RANDOM, 60,
        40, 86, 12, 0,  76, 0, 20, 60,  50, 70, 0, 40,  CW_12, 58, 24, TR_OCTAVE,
        0, 60, 100, 40,  0, 44, 30, 30,  30, 60, 100, 40,  0, 40, 20, 26,
        62, 0, 34, 14,  LT_COLOUR, 50, 40, LS_TRIANGLE, 1,  AP_UPDOWN, 5, 2, 50, 0}},
    {"PAPER CHOIR", {0, 0, 2, 1, OR_FORWARD, 50,
        60, 50, 30, 20,  40, 40, 40, 20,  40, 64, 70, 36,  CW_TRI, 50, 0, TR_FIFTH,
        0, 60, 100, 50,  20, 60, 80, 50,  44, 60, 100, 64,  4, 54, 20, 50,
        46, 0, 24, 60,  LT_COLOUR, 30, 70, LS_SINE, 1,  AP_UP, 2, 2, 100, 0}},
    {"SYMPATHY", {2, 0, 1, 1, OR_FORWARD, 70,
        74, 70, 14, 60,  40, 40, 40, 20,  100, 40, 30, 20,  CW_50, 50, 0, TR_OFF,
        0, 60, 100, 60,  20, 60, 80, 50,  46, 60, 90, 62,  0, 36, 0, 40,
        44, 70, 10, 46,  LT_TONE, 30, 20, LS_SINE, 0,  AP_RANDOM, 3, 2, 80, 0}},
    {"SLOW PARADE", {1, 3, 1, 0, OR_FORWARD, 45,
        80, 44, 60, 40,  36, 76, 70, 24,  20, 30, 14, 30,  CW_50, 50, 0, TR_OFF,
        0, 60, 100, 60,  46, 60, 100, 60,  50, 60, 100, 62,  0, 46, 0, 36,
        42, 14, 0, 56,  LT_PITCH, 36, 8, LS_WALK, 1,  AP_UP, 1, 1, 90, 0}},
    {"TOY SHOP", {1, 1, 1, 1, OR_RANDOM, 80,
        26, 92, 8, 0,  80, 10, 10, 80,  50, 100, 10, 60,  CW_50, 66, 40, TR_TRIAD,
        0, 40, 100, 30,  0, 36, 0, 30,  8, 40, 30, 30,  0, 40, 0, 26,
        64, 0, 28, 18,  LT_PITCH, 60, 10, LS_SINE, 0,  AP_UPDOWN, 5, 2, 40, 0}},
    {"FOUR FLOORS", {1, 1, 1, 1, OR_PITCH, 30,
        70, 60, 30, 40,  46, 50, 50, 30,  10, 56, 24, 34,  CW_25, 50, 0, TR_SEVENTH,
        0, 60, 100, 50,  24, 60, 90, 50,  40, 60, 100, 56,  0, 50, 30, 40,
        50, 0, 20, 36,  LT_VOLUME, 58, 30, LS_SINE, 0,  AP_UP, 3, 3, 60, 0}},
};

/* ---------------------------------------------------------------------------------------------- the SEQ
 * Steps of up to four notes, recorded one by one (REC, then the keys; keys held together are one step; SEL a rest). A step
 * keeps its keys, so a new KEY or SCALE plays it in the new way. Who plays each note is settled when it sounds. */
typedef struct { uint8_t note[SEQ_MAX][SEQ_POLY], cnt[SEQ_MAX], n, rate, gate, again; } seq_t;
static seq_t seq = {{{0}}, {0}, 0, 3, 80, 0};
static uint8_t rec_on, rec_fresh, rec_open;
static void seq_record(uint8_t note)
{
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; rec_open = 0; }
    if (!rec_open) { if (seq.n >= SEQ_MAX) return; seq.cnt[seq.n++] = 0; rec_open = 1; }
    uint32_t i = seq.n - 1u;
    if (seq.cnt[i] < SEQ_POLY) seq.note[i][seq.cnt[i]++] = note;
}
static void seq_rest(void)
{
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; }
    if (seq.n < SEQ_MAX) seq.cnt[seq.n++] = 0;
    rec_open = 0;
}
static int seq_ok(const seq_t *q)
{
    if (q->n > SEQ_MAX || q->rate >= RATES || q->gate < 10u || q->gate > 100u || q->again > 1u) return 0;
    for (uint32_t i = 0; i < q->n; i++) {
        if (q->cnt[i] > SEQ_POLY) return 0;
        for (uint32_t k = 0; k < q->cnt[i]; k++) if (q->note[i][k] > 127u) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------------------------------------- SAVE, the presets */
static struct { uint32_t magic; uint8_t used[USERS]; patch_t p[USERS]; } users;
static struct { uint32_t magic; seq_t seq; } sstore;
#define HKT_MAGIC 0x31544B48u                 /* "HKT1" */
static uint8_t preset;                          /* 0 .. 7 factory, 8 .. 15 USER */
static uint8_t preset_dirty;
static int patch_ok(const patch_t *q)           /* a sound read from flash, checked value by value */
{
    uint32_t t = 0;
    for (uint32_t i = 0; i < NPARAM; i++) { pdef_t d = pdef(i); if (q->v[i] < d.lo || q->v[i] > d.hi) return 0; }
    for (uint32_t i = 0; i < 4u; i++) t += q->v[i];
    return t != 0;
}
static uint8_t preset_there(uint32_t p) { return p < FACTORY || (p < FACTORY + USERS && users.used[p - FACTORY]); }
static void preset_load(uint8_t p)
{
    if (!preset_there(p)) p = 0;
    preset = p;
    preset_dirty = 0;
    for (uint32_t k = 0; k < sizeof pat.pad; k++) pat.pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) pat.v[k] = p < FACTORY ? factory[p].v[k] : users.p[p - FACTORY].v[k];
}
static char *preset_name(char *b, uint32_t p) { return p < FACTORY ? put_str(b, factory[p].name) : put_num(put_str(b, "USER "), (int32_t)(p - FACTORY + 1u), 0); }
static void store_load(void)
{
    if (blob_load(0, &users, sizeof users) < 0 || users.magic != HKT_MAGIC) {
        users.magic = HKT_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) users.used[i] = 0;
    }
    for (uint32_t i = 0; i < USERS; i++) if (users.used[i] != 1u || !patch_ok(&users.p[i])) users.used[i] = 0;
    if (blob_load(1, &sstore, sizeof sstore) >= 0 && sstore.magic == HKT_MAGIC && seq_ok(&sstore.seq)) seq = sstore.seq;
}
static int store_save(void)                     /* into this USER preset, or the first empty one (none: -1) */
{
    uint32_t u = preset >= FACTORY ? preset - FACTORY : USERS;
    if (u == USERS) for (u = 0; u < USERS && users.used[u]; u++) {}
    if (u == USERS) return -1;
    users.used[u] = 1;
    users.p[u] = pat;
    sstore.magic = HKT_MAGIC;
    sstore.seq = seq;
    if (blob_save(0, &users, sizeof users) < 0 || blob_save(1, &sstore, sizeof sstore) < 0) return -2;
    preset = (uint8_t)(FACTORY + u);
    preset_dirty = 0;
    set.start = preset;
    return settings_save(&set, sizeof set) < 0 ? -2 : 0;
}
static void midi_program(uint32_t p) { if (preset_there(p)) preset_load((uint8_t)p); }

static void glo_key(uint8_t note)               /* a key on the GLO page: the new KEY; everything moves with it */
{
    set.key = (uint8_t)(note % 12u);
    scale_apply();
}

/* ------------------------------------------------------------------------------------- the derived settings */
static int32_t note_step(int32_t note) { return scale_note_step(note); }   /* a key -> the nearest step of the scale */
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}

static void sound_publish(void)
{
    const uint8_t *v = pat.v;
    static uint8_t trill_was = 0xFF;
    for (uint32_t e = 0; e < NENG; e++) {
        turns[e] = v[PR_TURNS + e];
        for (uint32_t k = 0; k < 4u; k++) ek[e][k] = v[PR_EDIT + 4u * e + k];
        const uint8_t *a = &v[PR_ENV + 4u * e];
        e_atk[e] = (int32_t)((1u << 30) / blocks_of(time_ms[a[0]]));
        e_dec[e] = (int32_t)fall_q24[a[1]];
        e_sus[e] = a[2] * 32767 / 100;
        e_rel[e] = (int32_t)fall_q24[a[3]];
        static const int8_t at[NENG] = {-60, 34, -26, 70};   /* (SPREAD: where each one sits) */
        e_pan[e] = at[e] * v[PR_SPREAD] * 32767 / 10000;
    }
    order_now = v[PR_ORDER];
    if (v[CHIP_K + 3] != trill_was) { trill_was = v[CHIP_K + 3]; tune_seq++; }
    tone_q15 = (v[PR_TONE] - 50) * 655;
    reso_q15 = v[PR_RESO] * 327;
    echo_q15 = v[PR_ECHO] * 327;
    tick_frames_q8 = 44100u * 60u / 24u * 256u / bpm_now();
    uint32_t len = (18u * (tick_frames_q8 >> 4)) >> 5;   /* a dotted eighth, at 22.05 kHz */
    while (len > ECHO_LEN - 8u) len /= 2u;
    echo_len = len;
    static int16_t hall_was = -1;
    if (v[PR_HALL] != hall_was) {               /* (more HALL: more of it, and longer) */
        hall_was = v[PR_HALL];
        hall_configure(v[PR_HALL] != 0, (uint8_t)(52u + v[PR_HALL] * 48u / 100u), 40, (uint8_t)(v[PR_HALL] * 80u / 100u));
    }
    arp_on = v[PR_ARP_ON];
    arp_pattern = v[PR_PATTERN];
    arp_rate = v[PR_RATE];
    arp_range = v[PR_RANGE];
    arp_gate = v[PR_GATE];
    for (uint32_t i = 0; i < SEQ_MAX; i++) {
        uint32_t c = i < seq.n ? seq.cnt[i] : 0;
        for (uint32_t k = 0; k < c; k++) seq_stepv[i][k] = (int16_t)note_step(seq.note[i][k]);
        seq_cnt[i] = (uint8_t)c;
    }
    seq_rate = seq.rate;
    seq_gate = seq.gate;
    seq_again = seq.again;
    seq_n = seq.n;
    split_lo = lowest_note();
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = v[PR_LFO_ON];
    lfo_depth_q15 = v[PR_LFO_DEPTH] * 327;
    lfo_target = v[PR_LFO_TGT];
    lfo_shape = v[PR_LFO_SHAPE];
}

/* ---------------------------------------------------------------------------------------------- playing */
static void note_send(uint8_t on, uint8_t note, uint8_t vel, uint8_t eng) { ev_send(on ? EV_ON : EV_OFF, note, on ? note_step(note) : 0, vel, eng); }
static void all_off(void) { ev_send(EV_ALL_OFF, 0, 0, 0, 0); }
static void play(uint8_t on, uint8_t note, uint8_t eng)
{
    midi_send((on ? 0x90u : 0x80u) | midi_out_ch(), note, on ? 100u : 0u);
    note_send(on, note, 100, eng);
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }
static void hold_set(uint8_t on)
{
    hold_on = on;
    say(on ? "HOLD: THE NOTES GO ON" : "HOLD OFF: THEY END");
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static void live_note(uint32_t on, uint32_t note, uint32_t vel) { note_send((uint8_t)on, (uint8_t)(note & 127u), (uint8_t)(vel & 127u), ENG_TURN); }
static void live_panic(void) { all_off(); }
static void midi_cc(uint32_t n, uint32_t v)
{
    if (n == 1u) { pat.v[PR_LFO_DEPTH] = (uint8_t)(v * 100u / 127u); if (v) pat.v[PR_LFO_ON] = 1; }   /* the mod wheel */
    if (n >= 20u && n <= 23u) pat.v[PR_TONE + n - 20u] = (uint8_t)(v * 100u / 127u);
    if (n == 64u && (v >= 64u) != hold_on) hold_set(v >= 64u);                    /* the sustain pedal: HOLD */
    if (n == 80u) stay_on = v >= 64u;                                             /* CC 80: STAY */
}

/* -------------------------------------------------------------------------------------------- the screen
 * As the family's others: IBM Plex Mono, the title and the battery on top, the SOUND LINE under it on every page, a
 * picture, the four knobs numbered underneath, a hint at the bottom. HOCKET's own: each engine has a colour and a shape. */
#include "ui_font.h"
#include "hocket_boot_logo.h"

#define C_BG RGB(17, 18, 23)
#define C_INK RGB(236, 233, 224)
#define C_INK_DIM RGB(112, 114, 124)
#define C_STRING RGB(250, 190, 88)
#define C_BRASS RGB(255, 104, 78)
#define C_VOICE RGB(140, 168, 255)
#define C_CHIP RGB(104, 220, 150)
#define C_AMBER C_STRING
#define C_OFF RGB(142, 143, 152)
#define C_RULE RGB(50, 53, 64)
#define C_GRAPH RGB(32, 35, 44)
#define C_RED C_BRASS
static const uint16_t eng_col[NENG] = {C_STRING, C_BRASS, C_VOICE, C_CHIP};
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u

enum { P_HOME, P_FX, P_EDIT, P_ENV, P_LFO, P_ARP, P_SEQ, P_GLO };
static uint8_t glo_page2;

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label || *value) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        if (*label) x = cv_text(x, 0, &UI_BODY, label, C_INK, C_BG);
        int32_t w = text_w(&UI_BODY, value);
        if (w <= (int32_t)UI_WIDTH - x) cv_text((int32_t)UI_WIDTH - w, 0, &UI_BODY, value, value_colour, C_BG);
        else cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, value), ((int32_t)UI_BODY.h - (int32_t)UI_SMALL.h) / 2, &UI_SMALL, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_AMBER);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) {
                remaining = boot_logo_runs[run++];
                color = swap16(boot_logo_runs[run++]);
            }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    if (mhz >= 1000000u) { p = put_num(b, (int32_t)(mhz / 1000000u), 0); *p++ = '.'; *p++ = (char)('0' + mhz % 1000000u / 100000u); put_str(p, " KHZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    if (mhz < 100000u) { *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u); }
    put_str(p, " HZ");
}
static char *put_note(char *b, int32_t pitch)   /* "A3" (the nearest note, CONCERT taken out) */
{
    int32_t n = (pitch - set.concert * 256 / 100 + 128) >> 8;
    if (n < 0) n = 0;
    char *p = put_str(b, pc_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static uint16_t blend(uint16_t a, uint16_t b, int32_t t)   /* RGB565: a .. b, t 0 .. 256 */
{
    t = clampi(t, 0, 256);
    int32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31, rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ra + (rb - ra) * t / 256) << 11) | ((ga + (gb - ga) * t / 256) << 5) | (ba + (bb - ba) * t / 256));
}

/* an engine's shape: a string (a tall line), a horn's round note, an open mouth (a ring), a pixel (a square) */
static void shape(int32_t cx, int32_t cy, uint32_t e, int32_t r, uint16_t c, uint16_t bg)
{
    switch (e) {
    case EN_STRING: cv_rect(cx - (r > 5 ? 2 : 1), cy - r - 1, r > 5 ? 4 : 3, 2 * r + 3, c); break;
    case EN_BRASS: cv_disc(cx, cy, r, c); break;
    case EN_VOICE: cv_disc(cx, cy, r, c); cv_disc(cx, cy, r > 5 ? r - 3 : r - 2, bg); break;
    default: cv_rect(cx - r + 1, cy - r + 1, 2 * r - 1, 2 * r - 1, c); break;
    }
}

/* --- values as words */
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    if (id >= PR_ENV && id < PR_TONE) { if ((id - PR_ENV) % 4u == 2u) fmt(b, v, "%"); else fmt_ms(b, time_ms[v]); return; }
    switch (id) {
    case PR_EDIT: fmt_ms(b, time_ms[30u + v * 70u / 100u]); return;   /* STRING: RING */
    case PR_EDIT + 3: if (!v) put_str(b, "ONE STRING"); else fmt(b, v, "%"); return;
    case PR_EDIT + 4 * EN_BRASS + 1: fmt_ms(b, time_ms[20u + v * 50u / 100u]); return;
    case PR_EDIT + 4 * EN_VOICE: {              /* A, A-E, E ... */
        static const char vw[] = "AEIOU";
        uint32_t i = v / 25u, r = v % 25u;
        b[0] = vw[i]; b[1] = 0;
        if (r > 4u && r < 21u) { b[1] = ' '; b[2] = '>'; b[3] = ' '; b[4] = vw[i + 1u]; b[5] = 0; }
        else if (r >= 21u) b[0] = vw[i + 1u];
        return;
    }
    case PR_EDIT + 4 * EN_VOICE + 1: put_str(b, v < 20u ? "CHILD" : v < 42u ? "SMALL" : v < 60u ? "MIDDLE" : v < 82u ? "LARGE" : "GIANT"); return;
    case CHIP_K: put_str(b, chip_wave_names[v % CHIP_WAVES]); return;
    case CHIP_K + 1: if (v == 50u) put_str(b, "OFF"); else put_str(put_num(b, (v - 50) * 24 / 50, 1), " ST"); return;
    case CHIP_K + 3: put_str(b, trill_names[v % TRILLS]); return;
    case CHIP_K + 2: case PR_RESO: case PR_ECHO: case PR_HALL: case PR_SPREAD: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_TONE: if (v == 50u) put_str(b, "FLAT"); else put_num(put_str(b, v < 50u ? "DARK " : "BRIGHT "), v < 50u ? (50 - v) * 2 : (v - 50) * 2, 0); return;
    case PR_ORDER: put_str(b, order_names[v % ORDERS]); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_PATTERN: put_str(b, arp_names[v % ARP_PATTERNS]); return;
    case PR_RATE: put_str(b, rate_names[v % RATES]); return;
    case PR_RANGE: fmt(b, v, v == 1u ? " OCTAVE" : " OCTAVES"); return;
    case PR_GATE: if (v >= 100u) put_str(b, "TIED"); else fmt(b, v, "%"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    static const char *const ed[16] = {"RING", "BRIGHT", "PICK", "DOUBLE", "BRIGHT", "SWELL", "DETUNE", "BITE",
                                       "VOWEL", "SIZE", "BREATH", "VIBRATO", "WAVE", "SLIDE", "CRUSH", "TRILL"};
    static const char *const en[4] = {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"};
    static const char *const tail[] = {"TONE", "RESONATOR", "ECHO", "HALL", "TARGET", "RATE", "DEPTH", "SHAPE", "LFO",
                                       "PATTERN", "RATE", "RANGE", "GATE", "ARP"};
    if (id < 4u) return eng_names[id];
    if (id >= PR_TONE) return tail[id - PR_TONE];
    if (id >= PR_ENV) return en[(id - PR_ENV) % 4u];
    if (id >= PR_EDIT) return ed[id - PR_EDIT];
    return id == PR_ORDER ? "ORDER" : "SPREAD";
}

/* --- the SOUND LINE, on every page: the preset, the ARP, the SEQ, HOLD or STAY, the voices by engine, the level */
static void draw_sound_line(void)
{
    char b[40], *q = preset_name(b, preset);
    if (preset_dirty) q = put_str(q, "*");
    char c[24], *r = c;
    *r = 0;
    if (pat.v[PR_ARP_ON]) r = put_str(r, "ARP ");
    if (rec_on) r = put_str(r, "REC "); else if (clk_run && seq.n) r = put_str(r, "SEQ ");
    if (stay_on) r = put_str(r, "STAY "); else if (hold_on) r = put_str(r, "HOLD ");
    if (r > c) r[-1] = 0;
    cv_begin(UI_WIDTH, 16, C_BG);
    int32_t dots = (int32_t)UI_WIDTH - 40 - (int32_t)NV * 6;
    for (uint32_t i = 0; i < NV; i++) cv_rect(dots + (int32_t)i * 6, 5, 4, 7, v_on_pub[i] ? eng_col[v_eng_pub[i] % NENG] : i < nv_now ? C_RULE : C_BG);
    int32_t room = dots - 4, wc = c[0] ? text_w(&UI_SMALL, c) : 0;
    int32_t x = 0;
    if (!wc || text_w(&UI_SMALL, b) + 8 + wc <= room) x = cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG) + 8;
    if (wc) cv_text(x, 1, &UI_SMALL, c, C_AMBER, C_BG);
    int32_t w = 34, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 30000 ? C_BRASS : C_INK_DIM);
    cv_rect(x0 + 14000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- the notes as they came: one line, passed from engine to engine. (HOME: who plays next, too) */
static void draw_notes_pic(uint8_t home)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = home ? 152 : (int32_t)UI_WIDTH, dx = 14, top = 6, H = PIC_H - 14;
    uint32_t w = hist_w, n = (uint32_t)(W - 8) / (uint32_t)dx;
    if (n > w) n = w;
    static int32_t mid = 60 * 64;               /* (the picture follows the melody) */
    int32_t lo = 1 << 20, hi = -(1 << 20);
    for (uint32_t i = 0; i < n; i++) { int32_t p = hist[(w - 1u - i) % HIST].pitch; if (p < lo) lo = p; if (p > hi) hi = p; }
    int32_t span = 24 * 64;
    if (n) { mid = (lo + hi) / 2; if (hi - lo > span) span = hi - lo; }
    for (int32_t i = 0; i < 4; i++) cv_rect(0, top + 2 + i * (H - 4) / 3, W, 1, C_GRAPH);
    int32_t px = 0, py = 0;
    for (uint32_t pass = 0; pass < 2u; pass++)  /* (the line first, the notes on it) */
        for (uint32_t i = 0; i < n; i++) {
            uint32_t k = (w - 1u - i) % HIST;
            int32_t x = W - 9 - (int32_t)i * dx, y = clampi(top + H / 2 - (hist[k].pitch - mid) * (H - 8) / span, top + 2, top + H - 2);
            uint32_t e = hist[k].eng % NENG;
            if (!pass) { if (i) cv_line(px, py, x, y, C_RULE); }
            else shape(x, y, e, 4, blend(eng_col[e], C_BG, i < 3u ? 0 : (int32_t)(i - 2u) * 18), C_BG);
            px = x; py = y;
        }
    if (!w) cv_text(0, 24, &UI_SMALL, home ? "PLAY A FEW KEYS" : "ARP: PLAY THE KEYS HELD", C_OFF, C_BG);
    if (home) {
        int32_t x = 164;
        cv_rect(x - 6, 0, 1, PIC_H - 2, C_RULE);
        uint8_t ord = pat.v[PR_ORDER];
        if (ord == OR_PITCH) {                  /* the keyboard in parts */
            cv_text(x, 0, &UI_SMALL, "KEYS", C_OFF, C_BG);
            int32_t all = 0, at = 0;
            for (uint32_t i = 0; i < NENG; i++) all += pat.v[i];
            for (uint32_t i = 0; i < NENG && all; i++) { int32_t a = at * 44 / all; at += pat.v[i]; int32_t z = at * 44 / all; if (z > a) cv_rect(x + a, 22, z - a - 1, 26, eng_col[i]); }
        } else {
            uint32_t e = stay_on ? last_pub : next_pub;
            cv_text(x, 0, &UI_SMALL, stay_on ? "STAY" : "NEXT", stay_on ? C_AMBER : C_OFF, C_BG);
            shape(x + 20, 32, e % NENG, 10, eng_col[e % NENG], C_BG);
            cv_text(x, 50, &UI_SMALL, eng_names[e % NENG], eng_col[e % NENG], C_BG);
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}
static void draw_home_rows(void)                /* TURNS, as so many of the engine's shape */
{
    for (uint32_t k = 0; k < 4u; k++) {
        char n[3] = {(char)('1' + k), ' ', 0};
        uint8_t t = pat.v[PR_TURNS + k];
        cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        cv_text(x, 0, &UI_BODY, eng_names[k], t ? eng_col[k] : C_INK_DIM, C_BG);
        if (!t) cv_text((int32_t)UI_WIDTH - text_w(&UI_BODY, "OUT"), 0, &UI_BODY, "OUT", C_INK_DIM, C_BG);
        for (uint32_t i = 0; i < t; i++) shape((int32_t)UI_WIDTH - 7 - (int32_t)(t - 1u - i) * 16, (int32_t)UI_BODY.h / 2, k, 5, eng_col[k], C_BG);
        cv_blit(UI_LEFT, ROW_Y + k * ROW_H);
    }
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

/* --- EDIT: a picture of the engine */
static void draw_edit_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, mid = 30, prev = mid;
    const uint8_t *k = &pat.v[PR_EDIT + 4u * sel_eng];
    uint16_t c = eng_col[sel_eng], dim = blend(c, C_BG, 150);
    if (sel_eng == EN_STRING) {                 /* the string, pulled where it is picked; what is left of it after */
        int32_t x0 = 6, x1 = W - 6, at = x1 - (x1 - x0) * (6 + k[2] * 44 / 100) / 100, amp = 24;
        for (int32_t i = 4; i >= 0; i--) {
            int32_t a = amp * (i ? (20 + k[0] * 75 / 100) : 100) / 100;
            for (int32_t j = 1; j < i; j++) a = a * (20 + k[0] * 75 / 100) / 100;
            int32_t y = i & 1 ? mid + a : mid - a;
            uint16_t cc = i ? blend(c, C_BG, 110 + i * 30) : c;
            for (int32_t d = 0; d <= (k[3] && !i ? 1 : 0); d++) { cv_line(x0, mid + d * 5, at, y + d * 5, cc); cv_line(at, y + d * 5, x1, mid + d * 5, cc); }
        }
        cv_rect(x0 - 3, mid - 8, 3, 20, C_OFF);
        cv_rect(x1, mid - 8, 3, 20, C_OFF);
        cv_disc(at, mid - amp, 3, C_INK);
    } else if (sel_eng == EN_BRASS) {           /* how it opens */
        int32_t base = PIC_H - 6, H = 14 + k[0] * 34 / 100, len = 8 + k[1] * 150 / 100, s = 0;
        cv_rect(0, base, W, 1, C_RULE);
        for (int32_t x = 0; x < W; x++) {
            s += (32767 - s) / (len / 3 + 1) + 1;
            if (s > 32767) s = 32767;
            int32_t y = base - 4 - s * H / 32768;
            cv_rect(x, y, 1, base - y, dim);
            cv_rect(x, y, 1, 2 + k[3] / 34, c);
            if (k[2] && x % 3 == 0) { int32_t y2 = y + 3 + k[2] / 9; if (y2 < base) cv_pset(x, y2, C_INK); }
        }
    } else if (sel_eng == EN_VOICE) {           /* the three formants, and the mouth */
        int32_t base = PIC_H - 6, vw = k[0] * 1311, i = vw >> 15, fr = vw & 32767, fx[3], fa[3];
        if (i > 3) { i = 3; fr = 32767; }
        for (int32_t j = 0; j < 3; j++) {
            const int16_t *p = &vowel_p[i * 3 + j], *l = &vowel_a[i * 3 + j];
            fx[j] = (p[0] + (((p[3] - p[0]) * fr) >> 15) + 1500 - k[1] * 30 - 13500) * 150 / 13500;
            fa[j] = l[0] + (((l[3] - l[0]) * fr) >> 15);
        }
        static const int32_t lift[3] = {1, 2, 4};
        for (int32_t x = 0; x < 150; x++) {
            int32_t y = 2;
            for (int32_t j = 0; j < 3; j++) { int32_t d = x - fx[j], h = (int32_t)((fa[j] / 700) * lift[j]); if (h > 46) h = 46; y += h * 40 / (40 + d * d); }
            y += (k[2] * (int32_t)((uint32_t)(x * 7919) % 7u)) / 100;
            y = base - clampi(y, 1, 52);
            if (x) cv_line(x - 1, prev, x, y, c);
            cv_rect(x, y + 1, 1, base - y, dim);
            prev = y;
        }
        cv_rect(0, base, 150, 1, C_RULE);
        static const uint8_t mw[5] = {15, 18, 20, 10, 6}, mh[5] = {17, 9, 4, 12, 7};
        int32_t rx = mw[i] + (((mw[i + 1] - mw[i]) * fr) >> 15), ry = mh[i] + (((mh[i + 1] - mh[i]) * fr) >> 15);
        for (int32_t yy = -ry - 2; yy <= ry + 2; yy++)
            for (int32_t xx = -rx - 2; xx <= rx + 2; xx++) {
                int32_t o = xx * xx * 256 / ((rx + 2) * (rx + 2)) + yy * yy * 256 / ((ry + 2) * (ry + 2)), in = xx * xx * 256 / (rx * rx) + yy * yy * 256 / (ry * ry);
                if (o <= 256 && in > 256) cv_pset(182 + xx, mid + yy, c);
            }
    } else {                                    /* the wave, in its steps */
        static const uint8_t du[3] = {8, 16, 32};
        uint32_t r = 0x2545F491u;
        int32_t held = 0, hold = 1 + k[2] * 9 / 100, q = 0;
        for (int32_t x = 0; x < W; x++) {
            int32_t ph = x * 64 / 52 % 64, v;
            if (k[0] < 3u) v = ph < du[k[0]] ? 22 : -22;
            else if (k[0] == CW_TRI) v = ph < 32 ? (ph / 2) * 3 - 22 : 22 - ((ph - 32) / 2) * 3;
            else { if (x % 5 == 0) q = rnd_next(&r) & 1u ? 22 : -22; v = q; }
            if (x % hold == 0) held = v;
            int32_t y = mid - held;
            if (x) cv_line(x - 1, prev, x, y, c), cv_line(x - 1, prev + 1, x, y + 1, c);
            prev = y;
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ENV: the envelope's shape, the engine's name in its colour */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    const uint8_t *k = &pat.v[PR_ENV + 4u * sel_eng];
    uint16_t c = eng_col[sel_eng];
    int32_t W = (int32_t)UI_WIDTH, base = PIC_H - 4, top = 16, H = base - top;
    int32_t xa = 2 + k[0] * 50 / 100, xd = xa + 4 + k[1] * 50 / 100, xr = W - 6 - k[3] * 60 / 100;
    if (xr < xd + 12) xr = xd + 12;
    int32_t sy = base - k[2] * H / 100;
    cv_rect(0, base, W, 1, C_RULE);
    cv_line(0, base, xa, top, c);
    cv_line(xa, top, xd, sy, c);
    cv_line(xd, sy, xr, sy, c);
    cv_line(xr, sy, W - 1, base, c);
    cv_rect(xr, top, 1, base - top, C_RULE);
    const char *t = "LET GO";
    cv_text(xr - text_w(&UI_SMALL, t) - 3, 0, &UI_SMALL, t, C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: the TONE's tilt, the RESONATOR's four strings, the ECHO's repeats, the HALL falling away */
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t pw = 47, gap = 7, top = 14, H = PIC_H - top - 2;
    static const char *const nm[4] = {"TONE", "RESO", "ECHO", "HALL"};
    for (int32_t k = 0; k < 4; k++) {
        int32_t x = k * (pw + gap);
        cv_text(x, 0, &UI_SMALL, nm[k], k && !pat.v[PR_TONE + k] ? C_INK_DIM : C_INK, C_BG);
        cv_rect(x, top, pw, H, C_GRAPH);
    }
    int32_t t = (pat.v[PR_TONE] - 50) * (H / 2 - 5) / 50;
    cv_line(4, top + H / 2 + t, pw - 5, top + H / 2 - t, C_INK);
    cv_line(4, top + H / 2 + t + 1, pw - 5, top + H / 2 - t + 1, C_INK);
    int32_t x = pw + gap, r = pat.v[PR_RESO];
    for (int32_t i = 0; i < 4; i++) {
        int32_t y = top + 8 + i * (H - 16) / 3, a = r * 4 / 100;
        for (int32_t j = 3; j < pw - 3; j++) cv_pset(x + j, y + (sinq((uint32_t)j * 0x10000000u * (uint32_t)(i + 1)) * a >> 15), r ? eng_col[i] : C_RULE);
    }
    x = 2 * (pw + gap);
    int32_t h = pat.v[PR_ECHO] ? H - 8 : 0;
    for (int32_t i = 0; i < 5 && h > 1; i++) { cv_rect(x + 5 + i * 9, top + H - 3 - h, 3, h, i ? C_VOICE : C_INK); h = h * (30 + pat.v[PR_ECHO] * 50 / 100) / 100; }
    x = 3 * (pw + gap);
    h = pat.v[PR_HALL] * (H - 6) / 100;
    for (int32_t i = 0; i < 9 && h > 0; i++) { cv_rect(x + 3 + i * 5, top + H - 2 - h, 2, h, i ? C_VOICE : C_INK); h = h * 3 / 4; }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: its shape, a dot where it is (WALK: where it has wandered) */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shp)
{
    switch (shp) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    case LS_WALK: {                             /* (a fixed walk to show the shape) */
        int32_t v = 0, w = 0;
        uint32_t r = 0x2545F491u, steps = ph >> 25;
        for (uint32_t i = 0; i <= steps; i++) { v = clampi(v + (int32_t)(rnd_next(&r) >> 4) - 2048, -2400, 2400); w = clampi(w + v, -30000, 30000); }
        return w;
    }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shp = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shp) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    uint32_t ph = lfo_ph_pub;
    int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
    int32_t y = mid - (shp == LS_WALK ? lfo_now_pub : lfo_shape_at(ph, shp)) * amp / 32768;
    cv_disc(x, clampi(y, 3, PIC_H - 4), 3, C_CHIP);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- GLO: the key, its scale on a keyboard */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_BRASS, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, scales[scale_now.scale].name, C_INK, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10};
    static const uint8_t black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 26, kh = 34;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_BRASS : in ? C_INK : C_INK_DIM);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 20, C_BG);
            cv_rect(kx + 1, y, 7, 19, root ? C_BRASS : in ? C_AMBER : C_GRAPH);
        }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: a box a step: its note, and a dot for every other note in it */
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (!seq.n) {
        cv_text(0, 8, &UI_SMALL, rec_on ? "PLAY THE KEYS, STEP BY STEP" : "EMPTY. REC, THEN PLAY KEYS", rec_on ? C_AMBER : C_OFF, C_BG);
        cv_text(0, 26, &UI_SMALL, "SEL: A REST    HOLD SEQ: CLEAR", C_OFF, C_BG);
    }
    int32_t w = 24, h = 14;
    for (uint32_t i = 0; i < seq.n; i++) {
        int32_t x = (int32_t)(i % 8u) * (w + 2), y = (int32_t)(i / 8u) * (h + 2);
        uint8_t cur = (int32_t)i == seq_step_pub, on = seq.cnt[i];
        uint16_t bg = cur ? C_RULE : C_GRAPH, c = cur && on ? eng_col[last_pub % NENG] : on ? C_INK : C_INK_DIM;
        cv_rect(x, y, w, h, bg);
        char b[8];
        if (!on) put_str(b, "-"); else put_note(b, step_pitch(note_step(seq.note[i][0])));
        cv_text(x + 1, y, &UI_SMALL, b, c, bg);
        for (uint32_t k = 1; k < on; k++) cv_rect(x + w - 1 - (int32_t)k * 4, y + h - 2, 3, 2, c);
    }
    cv_blit(UI_LEFT, PIC_Y);
}
static void draw_seq_rows(void)
{
    char v[16];
    ui_row(0, "STEP", rate_names[seq.rate % RATES], C_INK);
    fmt(v, seq.n, seq.n == 1u ? " STEP" : " STEPS");
    ui_row(1, "STEPS", seq.n ? v : "EMPTY", C_INK);
    ui_row(2, "TURN", seq.again ? "STARTS OVER" : "RUNS ON", seq.again ? C_AMBER : C_INK);
    if (seq.gate >= 100u) put_str(v, "TIED"); else fmt(v, seq.gate, "%");
    ui_row(3, "GATE", v, C_INK);
}

static void draw_glo_rows(void)
{
    char v[24];
    if (glo_page2) {
        if (set.ch) fmt(v, set.ch, "");
        ui_row(0, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        put_str(put_num(v, set.concert, 1), " CENTS");
        ui_row(1, "CONCERT", set.concert ? v : "A = 440", set.concert ? C_AMBER : C_INK);
        fmt(v, (int32_t)load_pub, "%");
        ui_row(2, "LOAD", v, load_pub > 80u ? C_BRASS : C_INK);
        fmt(v, (int32_t)nv_now, "");
        ui_row(3, "VOICES", v, nv_now == NV ? C_INK : C_AMBER);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_BRASS);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, C_INK);
    fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
    ui_row(2, "TEMPO", v, C_INK);
    param_row(3, PR_SPREAD, C_INK);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}
static void param_turn(uint8_t id, int32_t d)
{
    if (!d || id >= NPARAM) return;
    pdef_t p = pdef(id);
    uint8_t was = pat.v[id];
    pat.v[id] = (uint8_t)step_clamp(was, d * p.step, p.lo, p.hi);
    if (id < 4u && !(pat.v[0] | pat.v[1] | pat.v[2] | pat.v[3])) { pat.v[id] = 1; say("ONE HAS TO PLAY"); }
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
    if (pat.v[id] != was) preset_dirty = 1;
}
static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a sound's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(PR_TURNS + k);
    case P_FX: return (int8_t)(PR_TONE + k);
    case P_EDIT: return (int8_t)(PR_EDIT + 4u * sel_eng + k);
    case P_ENV: return (int8_t)(PR_ENV + 4u * sel_eng + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(PR_PATTERN + k);
    default: return -1;
    }
}
static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) { param_turn((uint8_t)id, s[k]); continue; }
        if (page == P_SEQ) {
            if (k == 0) seq.rate = (uint8_t)step_clamp(seq.rate, s[k], 0, RATES - 1);
            if (k == 1) seq.n = (uint8_t)step_clamp(seq.n, s[k], seq.n ? 1 : 0, seq.n);   /* (it only trims) */
            if (k == 2) seq.again = s[k] > 0;
            if (k == 3) seq.gate = (uint8_t)step_clamp(seq.gate, s[k] * 5, 10, 100);
            continue;
        }
        if (glo_page2) {
            if (k == 0) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 1) { set.concert = (int8_t)step_clamp(set.concert, s[k], -50, 50); scale_apply(); }
        } else {
            if (k == 0) set.key = (uint8_t)((set.key + 120 + s[k]) % 12);
            if (k == 1) set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT);
            if (k == 2) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
            if (k == 3) param_turn(PR_SPREAD, s[k]);
            if (k < 2u) scale_apply();
        }
    }
}
static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_FX: return P_FX;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}
static const char *page_title(uint8_t page)
{
    static const char *const ed[NENG] = {"EDIT  STRING", "EDIT  BRASS", "EDIT  VOICE", "EDIT  CHIP"};
    static const char *const en[NENG] = {"ENV  STRING", "ENV  BRASS", "ENV  VOICE", "ENV  CHIP"};
    switch (page) {
    case P_HOME: return "HOCKET";
    case P_FX: return "FX";
    case P_EDIT: return ed[sel_eng % NENG];
    case P_ENV: return en[sel_eng % NENG];
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return pat.v[PR_ARP_ON] ? "ARP  ON" : "ARP  OFF";
    case P_SEQ: return rec_on ? "SEQ  REC" : clk_run ? "SEQ  PLAY" : "SEQ";
    default: return glo_page2 ? "GLO  2" : "GLO";
    }
}
static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer(hold_on ? "SEL: LET GO   HELD: STAY" : "SEL: HOLD   HELD: STAY", hold_on ? C_AMBER : C_OFF); break;
    case P_FX: ui_footer("ON EVERYTHING TOGETHER", C_OFF); break;
    case P_EDIT: ui_footer("SELECT: WHICH  HOLD EDIT: DICE", C_OFF); break;
    case P_ENV: ui_footer("SELECT: WHICH ENGINE", C_OFF); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer("ARP: ON / OFF", C_OFF); break;
    case P_SEQ: ui_footer(rec_on ? "REC: DONE   SEL: A REST" : seq.n ? "PLAY: PLAY IT   REC: AGAIN" : "REC: RECORD STEPS", rec_on ? C_AMBER : C_OFF); break;
    default: ui_footer(glo_page2 ? "GLO: KEY AND SCALE" : "KEYS: THE KEY  GLO: PAGE 2", C_OFF); break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(set.key); MIX(set.scale); MIX(set.concert); MIX(sel_eng);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME: MIX(hist_w); MIX(next_pub); MIX(last_pub); MIX(stay_on); break;
    case P_ARP: MIX(hist_w); break;
    case P_LFO: MIX(lfo_ph_pub >> 25); MIX(lfo_now_pub >> 10); break;
    case P_SEQ: MIX(seq.n); MIX(seq_step_pub); MIX(rec_on); MIX(last_pub); for (uint32_t i = 0; i < seq.n; i++) { MIX(seq.cnt[i]); MIX(seq.note[i][0]); } break;
    default: break;
    }
    return h;
}
static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(glo_page2); MIX(set.key); MIX(set.concert); MIX(sel_eng);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_GLO) { MIX(set.scale); MIX(set.ch); MIX(bpm_now()); MIX(clk_ext()); if (glo_page2) { MIX(load_pub); MIX(nv_now); } }
    if (page == P_SEQ) { MIX(seq.rate); MIX(seq.n); MIX(seq.again); MIX(seq.gate); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole)
{
    int8_t base = knob_param(page, 0);
    switch (page) {
    case P_HOME: draw_notes_pic(1); if (whole) draw_home_rows(); return;
    case P_FX: draw_fx_pic(); break;
    case P_EDIT: draw_edit_pic(); break;
    case P_ENV: draw_env_pic(); break;
    case P_LFO: draw_lfo_pic(); break;
    case P_ARP: draw_notes_pic(0); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); return;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); return;
    }
    if (!whole || base < 0) return;
    for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(base + (int8_t)k), page == P_EDIT || page == P_ENV ? eng_col[sel_eng] : C_INK);
}

/* EDIT held: this engine's four knobs, somewhere new */
static void dice(void)
{
    static uint32_t r = 0x6C8E9CF5u;
    r ^= fm1_ms * 2654435761u;
    for (uint32_t k = 0; k < 4u; k++) {
        uint32_t id = PR_EDIT + 4u * sel_eng + k;
        pdef_t p = pdef(id);
        rnd_next(&r);
        pat.v[id] = (uint8_t)(p.lo + rnd_next(&r) % ((uint32_t)(p.hi - p.lo) / p.step + 1u) * p.step);
    }
    preset_dirty = 1;
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0}, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF, sel_stayed = 0, long_done = 0;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    uint8_t key_note[27] = {0};                 /* (the note each key started: OCT may move while it is down) */
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.key = 0; set.scale = 2; set.octave = 0; set.concert = 0; set.tempo = 100; set.start = 0;
    }
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 100;
    clk_tempo = set.tempo;
    if (set.ch > 16u) set.ch = 0;
    if (set.key > 11u) set.key = 0;
    if (set.scale >= SCALE_COUNT) set.scale = 2;
    if (set.octave < -1 || set.octave > 2) set.octave = 0;
    if (set.concert < -50 || set.concert > 50) set.concert = 0;
    midi_ch = set.ch;
    store_load();
    preset_load(set.start);
    scale_apply();
    sound_publish();
    turn_restart++;

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- buttons: pages on press; holds; taps on release */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -1, 2);
                    char *p = put_str(msg, "OCTAVE ");
                    if (set.octave) put_num(p, set.octave, 1); else put_str(p, "0");
                    say(msg);
                }
                if (i == BTN_SEL) sel_stayed = 0;
                if (i == BTN_SEQ) long_done &= (uint8_t)~1u;
                if (i == BTN_SAVE) long_done &= (uint8_t)~2u;
                if (i == BTN_EDIT) long_done &= (uint8_t)~4u;
                if (i == BTN_HOME && (was_on_page & bit)) { turn_restart++; say("FROM THE FIRST ONE"); }
            }
            /* SEQ held on its page: cleared. SAVE held on a USER preset: erased. EDIT held on its page: DICE */
            if (i == BTN_SEQ && (held_b & bit) && !(long_done & 1u) && page == P_SEQ && (was_on_page & bit) && now - held_since[i] >= LONG_MS) {
                long_done |= 1u;
                seq.n = 0;
                rec_on = 0;
                say("SEQ CLEARED");
            }
            if (i == BTN_SAVE && (held_b & bit) && !(long_done & 2u) && now - held_since[i] >= LONG_MS) {
                long_done |= 2u;
                if (preset >= FACTORY) {
                    users.used[preset - FACTORY] = 0;
                    if (set.start == preset) { set.start = 0; settings_save(&set, sizeof set); }
                    blob_save(0, &users, sizeof users);
                    preset_load(0);
                    say("ERASED");
                } else say("A FACTORY SOUND: IT STAYS");
            }
            if (i == BTN_EDIT && (held_b & bit) && !(long_done & 4u) && page == P_EDIT && (was_on_page & bit) && now - held_since[i] >= PUSH_MS + 50u) {
                long_done |= 4u;
                dice();
                say("DICE: A NEW SOUND");
            }
            /* SEL held: STAY, for as long as it is held */
            if (i == BTN_SEL && (held_b & bit) && !rec_on && now - held_since[i] >= PUSH_MS) {
                if (!sel_stayed) say("STAY: THE TURN WAITS");
                sel_stayed = 1;
                stay_on = 1;
            }
            if (rel & bit) {
                if (i == BTN_GLO && (was_on_page & bit)) glo_page2 = !glo_page2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; preset_dirty = 1; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) { pat.v[PR_ARP_ON] = !pat.v[PR_ARP_ON]; preset_dirty = 1; say(pat.v[PR_ARP_ON] ? "ARP ON: HOLD SOME KEYS" : "ARP OFF"); }
                if (i == BTN_PLAY) {
                    clock_toggle();
                    if (!seq.n) say("NO SEQ: REC IT ON SEQ");
                }
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    rec_fresh = rec_on;
                    if (rec_on) page = P_SEQ;
                    rec_open = 0;
                    say(rec_on ? "REC: PLAY NOTES OR CHORDS" : "RECORDED");
                }
                if (i == BTN_SEL) {
                    if (sel_stayed) { stay_on = 0; sel_stayed = 0; say("THE TURN MOVES ON"); }
                    else if (rec_on) { seq_rest(); say("A REST"); }
                    else hold_set(!hold_on);
                }
                if (i == BTN_SAVE && !(long_done & 2u)) {   /* SAVE: this sound, the SEQ and the settings */
                    int r = store_save();
                    if (r) say(r == -1 ? "USER IS FULL: PICK ONE FIRST" : "COULD NOT SAVE");
                    else { preset_name(put_str(msg, "SAVED: "), preset); say(msg); }
                }
            }
        }

        /* ---- encoders: SELECT: the engine; ALGORITHM: ORDER; PRESETS */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            sel_eng = (uint8_t)(((int32_t)sel_eng + 64 + e) % (int32_t)NENG);
            if (page != P_EDIT && page != P_ENV) { put_str(put_str(msg, "EDIT, ENV: "), eng_names[sel_eng]); say(msg); }
        }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) { param_turn(PR_ORDER, e); turn_restart++; fmt_param(put_str(msg, "ORDER: "), PR_ORDER); say(msg); }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            int32_t p = preset, d = e > 0 ? 1 : -1;
            for (int32_t i = 0; i < (e > 0 ? e : -e); i++) do p = (p + d + 16) % 16; while (!preset_there((uint32_t)p));
            preset_load((uint8_t)p);
            turn_restart++;
            preset_name(msg, preset);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: a chord each, the scale in it */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        if (!keys) rec_open = 0;
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t note = lowest_note() + (int32_t)k;
            if ((up >> k & 1u) && key_note[k]) { play(0, key_note[k], 0); key_note[k] = 0; }
            if (down >> k & 1u) {
                if (page == P_GLO) {
                    glo_key((uint8_t)note);
                    put_str(put_str(msg, "KEY "), pc_names[set.key % 12u]);
                    say(msg);
                } else {
                    key_note[k] = (uint8_t)note;
                    play(1, (uint8_t)note, page == P_EDIT || page == P_ENV ? sel_eng : ENG_TURN);
                    if (rec_on) seq_record((uint8_t)note);
                }
            }
        }

        midi_poll(0);
        sound_publish();
        if (message && now - message_at > 1500u && !sel_stayed) message = 0;

        /* ---- LEDs: the keys held lit; the scale's notes glow. SEL: lit in STAY, glowing with HOLD */
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t n = lowest_note() + (int32_t)k, pc = (n + 1200) % 12;
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), scale_contains((uint8_t)pc));
        }
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key(BTN_SEL, stay_on);
        fm1_led_key_glow(BTN_SEL, hold_on);
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_HOME, page == P_HOME);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON]);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, seq.n != 0);
        fm1_led_key(BTN_PLAY, clk_run);
        fm1_led_key(BTN_REC, rec_on && (now / 300u & 1u));

        /* ---- the screen */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        const char *title = page_title(page);
        uint16_t tc = page == P_EDIT || page == P_ENV ? eng_col[sel_eng] : C_INK;
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, tc, 0);
            title_state = ts;
        }
        uint32_t vs = 2166136261u;
        for (uint32_t i = 0; i < NV; i++) vs = (vs ^ (v_on_pub[i] ? 1u + v_eng_pub[i] : 0u)) * 16777619u;
        uint32_t ls = vs ^ (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)preset << 8 ^ (uint32_t)preset_dirty << 13 ^ (uint32_t)pat.v[PR_ARP_ON] << 16 ^ (uint32_t)rec_on << 27 ^
                      (uint32_t)(clk_run && seq.n) << 28 ^ (uint32_t)hold_on << 17 ^ (uint32_t)stay_on << 18 ^ (uint32_t)(lim_pub < 30000) << 26;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)glo_page2 << 13 ^ (uint32_t)hold_on << 14 ^ (uint32_t)rec_on << 15 ^ (uint32_t)(seq.n != 0) << 16;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_INK); else draw_footer(page);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}
