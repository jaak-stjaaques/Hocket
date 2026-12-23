/* SPDX-License-Identifier: GPL-3.0-only */
/* HOCKET's sound: four engines that take turns. Everything here runs in the audio interrupt (or is set up for it by the
 * main loop).
 *
 *   THE TURN   every note that starts (a key, the ARP, the SEQ, MIDI) goes to the engine whose turn it is, and the turn
 *              moves on. TURNS: how many notes in a row each engine gets (0: it is skipped). ORDER: who comes next. The
 *              next one is always settled ahead, so the screen can show it. A note keeps its engine until it ends.
 *   STRING     Karplus-Strong: a burst of noise in a tuned loop. RING, BRIGHT, PICK (where it is heard), DOUBLE (a second
 *              string, a little out of tune). With HOLD on it is bowed by itself: it goes on for ever.
 *   BRASS      two saws through a low-pass that opens slowly. BRIGHT, SWELL, DETUNE, BITE.
 *   VOICE      a saw and some breath through three formants. VOWEL, SIZE, BREATH, VIBRATO.
 *   CHIP       a pulse, a stepped triangle or noise. WAVE, SLIDE, CRUSH, TRILL (a chord as a fast arpeggio).
 *   THE ROOM   everything together: TONE, RESONATOR (four strings tuned to the KEY that ring along), ECHO, HALL.
 *
 * Eight voices, any engine on any of them. Every number is an integer (no FPU): the sound is Q14 (16384 = 1.0); pitches
 * are 1/256 semitone (Q8). The control rate is a block of 16 frames. */
#include "hocket_tables.h"

#define SUB 16u
#define Q15 32767
#define NV 8u                                   /* voices */
#define NLV 7u                                  /* rows of the saw, an octave apart */
#define LIM_T 14000                             /* the limiter turns down what goes over this */
#define LIM_CEIL 16000                          /* and nothing goes over this */

#ifdef DINGHY_HOST
#define POOL
#else
#define POOL __attribute__((section(".pool")))
#endif

#define INL static inline __attribute__((always_inline))
static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
INL int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
INL int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static uint32_t rnd_next(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 16; }   /* 0..65535 */

static uint32_t exp2_at(uint32_t r)             /* r 0 .. 3071 -> 2^(r / 3072), Q30 */
{
    uint32_t i = r >> 2, f = r & 3u, a = exp2_q30[i];
    return a + (((exp2_q30[i + 1u] - a) * f) >> 2);
}
static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones) -> the phase step a 44.1 kHz frame */
{
    p = clampi(p, 0, 135 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u;
    return (uint32_t)(((uint64_t)INC_NOTE0 * exp2_at(r)) >> 30) << oct;
}
static uint32_t pitch_period(int32_t p)         /* a pitch -> its period in frames, Q16 */
{
    uint32_t x = (uint32_t)(33792 - clampi(p, 0, 33792)), oct = x / 3072u, r = x - oct * 3072u;
    return (uint32_t)(((uint64_t)172608u * exp2_at(r)) >> 30) << oct;   /* (5394 frames at note 0, / 2^11) */
}
static int32_t svf_k(int32_t p) { return clampi((int32_t)(pitch_inc(p) / 20861u), 60, 31000); }   /* 2 pi f / fs, Q15 */
static int32_t lpk_at(int32_t p)                /* a cutoff (Q8 pitch) -> a one-pole low-pass's coefficient (Q15) */
{
    p = clampi(p, 0, 136 * 256 - 1);
    uint32_t i = (uint32_t)p >> 6, f = (uint32_t)p & 63u;
    int32_t a = (int32_t)lp_k[i], b = (int32_t)lp_k[i + 1u];
    return (a + (((b - a) * (int32_t)f) >> 6)) >> 1;
}
INL int32_t wt(const int16_t *t, uint32_t ph)
{
    const int16_t *p = t + (ph >> 22);
    int32_t a = p[0];
    return a + (((p[1] - a) * (int32_t)((ph >> 7) & 32767u)) >> 15);
}
INL int32_t tanh15(int32_t x)                   /* x Q13 (8192 = 1.0) -> tanh, Q15 */
{
    x = clampi(x + 32768, 0, 65535);
    int32_t i = x >> 6, a = tanh_tab[i];
    return a + (((tanh_tab[i + 1] - a) * (x & 63)) >> 6);
}

/* ============================================================================ the main loop's settings (published) */
enum { EN_STRING, EN_BRASS, EN_VOICE, EN_CHIP, NENG };
static const char *const eng_names[NENG] = {"STRING", "BRASS", "VOICE", "CHIP"};
enum { OR_FORWARD, OR_BACKWARD, OR_PENDULUM, OR_RANDOM, OR_PITCH, ORDERS };
static const char *const order_names[ORDERS] = {"FORWARD", "BACKWARD", "BACK AND FORTH", "RANDOM", "BY PITCH"};
enum { LT_PITCH, LT_COLOUR, LT_TONE, LT_VOLUME, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"PITCH", "COLOUR", "TONE", "VOLUME"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LS_WALK, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM", "WALK"};
enum { CW_12, CW_25, CW_50, CW_TRI, CW_NOISE, CHIP_WAVES };
static const char *const chip_wave_names[CHIP_WAVES] = {"PULSE 12", "PULSE 25", "SQUARE", "TRIANGLE", "NOISE"};
enum { TR_OFF, TR_OCTAVE, TR_FIFTH, TR_TRIAD, TR_SEVENTH, TRILLS };
static const char *const trill_names[TRILLS] = {"OFF", "OCTAVE", "FIFTH", "TRIAD", "SEVENTH"};

static volatile uint8_t turns[NENG] = {1, 1, 1, 1}, order_now;
static volatile uint8_t ek[NENG][4];            /* each engine's four EDIT knobs */
static volatile int32_t e_atk[NENG], e_dec[NENG], e_sus[NENG], e_rel[NENG];   /* Q30, Q24, Q15, Q24 */
static volatile int32_t e_pan[NENG];            /* SPREAD: -Q15 .. Q15 */
static volatile int32_t tone_q15, reso_q15, echo_q15;   /* -Q15 .. Q15, 0 .. Q15, 0 .. Q15 */
static volatile uint32_t echo_len = 8000;       /* 22.05 kHz frames */
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
static volatile uint32_t hold_on, stay_on;      /* HOLD; SEL held: the turn stays */
static volatile int32_t split_lo = 41;          /* BY PITCH: the lowest key */
static volatile uint32_t tune_seq;              /* (the key, the scale or CONCERT changed) */
static volatile uint32_t turn_restart;          /* counts: back to the first engine */

/* the ARP */
enum { AP_UP, AP_DOWN, AP_UPDOWN, AP_PLAYED, AP_RANDOM, AP_CHORD, ARP_PATTERNS };
static const char *const arp_names[ARP_PATTERNS] = {"UP", "DOWN", "UP AND DOWN", "AS PLAYED", "RANDOM", "CHORD"};
static const uint8_t rate_div[] = {48, 24, 16, 12, 8, 6, 4, 3};   /* ticks of 24 a quarter */
static const char *const rate_names[] = {"1/2", "1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
#define RATES (sizeof rate_div)
static volatile uint32_t arp_on, arp_pattern, arp_rate = 3, arp_range = 1, arp_gate = 60;
static volatile uint32_t tick_frames_q8 = 235200;   /* frames a tick (24 a quarter), Q8 */

/* the SEQ: up to 32 steps of up to four notes, as scale steps */
#define SEQ_MAX 32u
#define SEQ_POLY 4u
static volatile int16_t seq_stepv[SEQ_MAX][SEQ_POLY];
static volatile uint8_t seq_cnt[SEQ_MAX];       /* notes in the step (0: a rest) */
static volatile uint32_t seq_n, seq_rate = 3, seq_gate = 80, seq_again;   /* seq_again: the turn starts over with the loop */
static volatile int32_t seq_step_pub = -1;

/* for the screen */
static volatile int32_t out_lev_pub, lim_pub = Q15;
static volatile uint32_t lfo_ph_pub;
static volatile int32_t lfo_now_pub;
static volatile uint8_t next_pub, last_pub, v_on_pub[NV], v_eng_pub[NV];
#define HIST 64u
static volatile struct { uint8_t eng, src; int16_t pitch; } hist[HIST];   /* the notes, as they came (pitch: Q6) */
static volatile uint32_t hist_w;

/* ======================================================================================= the notes (queue) */
enum { EV_OFF, EV_ON, EV_ALL_OFF };
enum { SRC_KEY, SRC_ARP, SRC_SEQ };
#define ENG_TURN 0xFFu                          /* (a note for whoever's turn it is) */
typedef struct { uint8_t type, note, vel, eng; int16_t step; } nev_t;
#define NQ 64u
static nev_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void ev_send(uint8_t type, uint8_t note, int32_t step, uint8_t vel, uint8_t eng)   /* (the main loop) */
{
    if (nq_w - nq_r >= NQ) return;
    nev_t e = {type, note, vel, eng, (int16_t)step};
    nq[nq_w % NQ] = e;
    nq_w++;
}

/* ============================================================================================== the voices */
#define KS_LEN 1280u                            /* the longest string: 34 Hz */
static int16_t ks_buf[NV][2][KS_LEN] POOL;
typedef struct {
    uint8_t on, eng, note, src, gate, held, stage, row;
    uint32_t age;
    int32_t left;                               /* frames until the ARP or the SEQ lets it go (0: a key's) */
    int16_t step;
    uint32_t seq;
    int32_t pitch, vel;                         /* Q8, Q15 */
    int32_t envq, amp, last;                    /* the envelope Q30; its level; the last sample (for a clean steal) */
    uint32_t ph[2], inc[2], t;                  /* t: blocks since it started */
    int32_t f[6];                               /* filters */
    int32_t sw;                                 /* BRASS: how far it has opened, Q15 */
    uint32_t w, exc;                            /* STRING: where it writes; frames of the burst left */
    int32_t lp[2], ap[2][2], dc[2], ex_lp, lev;
    uint32_t rnd, crush;
    int32_t keep;                               /* CHIP: the crushed sample */
    int32_t quiet;                              /* blocks of silence */
    int32_t tr[4]; uint8_t ntr;                 /* TRILL's pitches */
} voice_t;
static voice_t vo[NV];
static uint32_t age_ctr, nv_now = NV;
static int32_t pop_l, pop_r;                    /* what a stolen voice left behind, fading */

static int32_t step_pitch(int32_t step);        /* (dinghy.c) a scale step -> a pitch, KEY, SCALE and CONCERT in it */
static int32_t scale_near(int32_t step, int32_t want);

/* ---- the turn */
static uint8_t t_next, t_last;                  /* who plays next; who played last */
static uint8_t t_run;                           /* how many in a row it has had */
static int8_t t_dir = 1;
static uint32_t t_rnd = 0x3C6EF372u, t_seen;
static uint8_t turn_first(void) { for (uint8_t i = 0; i < NENG; i++) if (turns[i]) return i; return 0; }
static uint8_t turn_step(uint8_t from, int32_t d)   /* the next engine that has turns, that way round */
{
    uint8_t e = from;
    for (uint32_t i = 0; i < NENG; i++) { e = (uint8_t)((e + NENG + d) % NENG); if (turns[e]) return e; }
    return from;
}
static void turn_reset(void)
{
    t_dir = 1;
    t_run = 0;
    t_next = turn_first();
    if (order_now == OR_BACKWARD) t_next = turn_step(0, -1);
}
static uint8_t turn_take(int32_t pitch)
{
    if (order_now == OR_PITCH) {                /* the keyboard in parts, low to high, as wide as their TURNS */
        int32_t all = 0, at;
        for (uint32_t i = 0; i < NENG; i++) all += turns[i];
        at = clampi((((pitch + 128) >> 8) - split_lo) * all, 0, 27 * all - 1) / 27;
        for (uint8_t i = 0; i < NENG; i++) { if (at < turns[i]) return t_last = i; at -= turns[i]; }
        return t_last = turn_first();
    }
    if (stay_on && turns[t_last]) return t_last;
    if (!turns[t_next]) { t_next = turn_step(t_next, order_now == OR_BACKWARD ? -1 : 1); t_run = 0; }
    uint8_t e = t_next;
    if (++t_run >= turns[e]) {
        t_run = 0;
        uint32_t live = 0;
        for (uint32_t i = 0; i < NENG; i++) live += turns[i] != 0;
        if (live > 1u) switch (order_now) {
        case OR_BACKWARD: t_next = turn_step(e, -1); break;
        case OR_PENDULUM: {
            int32_t i = e + t_dir;
            while (i >= 0 && i < (int32_t)NENG && !turns[i]) i += t_dir;
            if (i < 0 || i >= (int32_t)NENG) { t_dir = (int8_t)-t_dir; i = e + t_dir; while (i >= 0 && i < (int32_t)NENG && !turns[i]) i += t_dir; }
            t_next = (uint8_t)i;
            break;
        }
        case OR_RANDOM: {                       /* anyone but the one that just played */
            uint32_t k = rnd_next(&t_rnd) % (live - 1u);
            for (uint8_t i = 0; i < NENG; i++) if (turns[i] && i != e && !k--) { t_next = i; break; }
            break;
        }
        default: t_next = turn_step(e, 1); break;
        }
    }
    return t_last = e;
}

/* ---- a note starts */
static void voice_drop(voice_t *v)              /* (its last sample fades, so taking it away does not click) */
{
    int32_t p = e_pan[v->eng];
    pop_l += mul15(v->last, p > 0 ? Q15 - p : Q15);
    pop_r += mul15(v->last, p < 0 ? Q15 + p : Q15);
    v->last = 0;
    v->on = 0;
}
static void note_start(uint8_t note, int32_t step, uint32_t vel, uint8_t src, int32_t left, uint8_t eng)
{
    int32_t pitch = step_pitch(step);
    uint8_t e = eng < NENG ? eng : turn_take(pitch);
    if (src == SRC_KEY)                         /* (the same key again: the note moves on to the next engine) */
        for (uint32_t i = 0; i < NV; i++) if (vo[i].on && vo[i].src == SRC_KEY && vo[i].note == note) vo[i].gate = vo[i].held = 0;
    uint32_t pick = NV, best = 0;
    for (uint32_t i = 0; i < nv_now; i++) {     /* a free voice; else one let go; else one held; else the oldest */
        const voice_t *v = &vo[i];
        uint32_t score = !v->on ? 4u : !v->gate && !v->held ? 3u : v->held ? 2u : 1u;
        if (pick == NV || score > best || (score == best && v->age < vo[pick].age)) { best = score; pick = i; }
    }
    voice_t *v = &vo[pick];
    if (v->on) voice_drop(v);
    uint32_t r = v->rnd ^ (age_ctr * 2654435761u) ^ (pick << 20);
    *v = (voice_t){0};
    v->rnd = r | 1u;
    v->on = 1; v->eng = e; v->note = note; v->src = src; v->gate = 1;
    v->age = ++age_ctr;
    v->left = left;
    v->step = (int16_t)step;
    v->seq = ~tune_seq;
    v->vel = 14000 + (int32_t)vel * 147;
    v->ph[0] = rnd_next(&v->rnd) << 16;
    v->ph[1] = rnd_next(&v->rnd) << 16;
    if (e == EN_CHIP) v->ph[0] = 0;
    if (e == EN_STRING) {
        for (uint32_t s = 0; s < 2u; s++) for (uint32_t i = 0; i < KS_LEN; i++) ks_buf[pick][s][i] = 0;
        v->exc = 1u;                            /* (its length: when it is tuned) */
    }
    hist[hist_w % HIST].eng = e;
    hist[hist_w % HIST].src = src;
    hist[hist_w % HIST].pitch = (int16_t)(pitch >> 2);
    hist_w++;
}

/* ---- the keys held, for the ARP too */
#define NHELD 12u
static struct { uint8_t note, down; int16_t step; uint8_t vel; } kh[NHELD];
static uint32_t kh_n;
static uint8_t arp_was;
static void kh_remove(uint32_t i) { for (; i + 1u < kh_n; i++) kh[i] = kh[i + 1u]; kh_n--; }
static uint32_t kh_down(void) { uint32_t n = 0; for (uint32_t i = 0; i < kh_n; i++) n += kh[i].down; return n; }

static void key_on(uint8_t note, int32_t step, uint8_t vel, uint8_t eng)
{
    if (arp_on && hold_on && !kh_down()) kh_n = 0;   /* (HOLD with the ARP: a new chord takes the old one's place) */
    for (uint32_t i = 0; i < kh_n; i++) if (kh[i].note == note) { kh_remove(i); break; }
    if (kh_n == NHELD) kh_remove(0);
    kh[kh_n].note = note; kh[kh_n].down = 1; kh[kh_n].step = (int16_t)step; kh[kh_n].vel = vel;
    kh_n++;
    if (!arp_on) note_start(note, step, vel, SRC_KEY, 0, eng);
}
static void key_off(uint8_t note)
{
    for (uint32_t i = 0; i < kh_n; i++)
        if (kh[i].note == note) { if (hold_on && arp_on) kh[i].down = 0; else kh_remove(i); break; }
    for (uint32_t i = 0; i < NV; i++) {
        voice_t *v = &vo[i];
        if (v->on && v->src == SRC_KEY && v->gate && v->note == note) { if (hold_on) v->held = 1; v->gate = 0; }
    }
}
static void src_release(uint8_t src) { for (uint32_t i = 0; i < NV; i++) if (vo[i].src == src) vo[i].gate = vo[i].held = 0; }
static void keys_all_off(void) { kh_n = 0; for (uint32_t i = 0; i < NV; i++) vo[i].gate = vo[i].held = 0; }

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_keep, lfo_prev_half, lfo_walk, lfo_walkv;
static int32_t lfo_value(uint32_t ph)           /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half) { lfo_prev_half = (int32_t)(ph >> 31); lfo_keep = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_keep;
    case LS_WALK: return lfo_walk;
    default: return sinq(ph);
    }
}
static void lfo_walk_block(uint32_t n)          /* WALK: a drift, its speed set by RATE (mirrors at +-1) */
{
    int32_t sp = (int32_t)((lfo_inc >> 8) * n >> 10);
    if (sp < 1) sp = 1;
    int32_t v = clampi(lfo_walkv + mul15((int32_t)rnd_next(&lfo_rnd) - 32768, sp >> 1), -sp, sp), w = lfo_walk + v;
    if (w > 32767) { w = 65534 - w; v = -v; }
    if (w < -32767) { w = -65534 - w; v = -v; }
    lfo_walkv = v;
    lfo_walk = clampi(w, -32767, 32767);
}

/* ================================================================================ the ARP and the SEQ, on one grid */
/* A steady grid of ticks (24 a quarter): the transport's when it runs, else its own. The ARP's first note, after silence,
 * comes at once and the grid starts with it. */
static uint32_t grid_tick, grid_acc, arp_pos, arp_rnd = 0x2545F491u;
static uint32_t arp_grid_last = ~0u;
static int32_t seq_cur = -1;
static int32_t frames_of(uint32_t ticks, uint32_t pct)
{
    if (pct >= 100u) return (int32_t)((ticks * tick_frames_q8) >> 8) + 2 * (int32_t)SUB;   /* (tied: a hair into the next) */
    return clampi((int32_t)(((ticks * tick_frames_q8) >> 8) * pct / 100u), 2 * SUB, 1 << 28);
}
static void arp_play(void)
{
    uint32_t n = kh_n, range = arp_range, total = n * range, len;
    if (!n) return;
    uint8_t ord[NHELD];                         /* the keys, low to high (AS PLAYED: as they came) */
    for (uint32_t i = 0; i < n; i++) ord[i] = (uint8_t)i;
    if (arp_pattern != AP_PLAYED)
        for (uint32_t i = 1; i < n; i++)
            for (uint32_t j = i; j && kh[ord[j]].step < kh[ord[j - 1u]].step; j--) { uint8_t t = ord[j]; ord[j] = ord[j - 1u]; ord[j - 1u] = t; }
    int32_t left = frames_of(rate_div[arp_rate % RATES], arp_gate), octave = scale_near(0, 24);
    if (arp_pattern == AP_CHORD) {
        uint32_t o = arp_pos++ % range;
        for (uint32_t i = 0; i < n && i < 4u; i++) note_start(kh[ord[i]].note, kh[ord[i]].step + octave * (int32_t)o, kh[ord[i]].vel, SRC_ARP, left, ENG_TURN);
        return;
    }
    uint32_t at;
    switch (arp_pattern) {
    case AP_DOWN: at = total - 1u - arp_pos % total; break;
    case AP_UPDOWN: len = total > 1u ? 2u * total - 2u : 1u; at = arp_pos % len; if (at >= total) at = len - at; break;
    case AP_RANDOM: at = rnd_next(&arp_rnd) % total; break;
    default: at = arp_pos % total; break;
    }
    arp_pos++;
    uint32_t k = ord[at % n];
    note_start(kh[k].note, kh[k].step + octave * (int32_t)(at / n), kh[k].vel, SRC_ARP, left, ENG_TURN);
}
static void grid_block(uint32_t n)
{
    uint8_t run = arp_on && kh_n;
    if (arp_on != arp_was) {                    /* on: the keys' voices make room. off: nothing stays latched */
        arp_was = (uint8_t)arp_on;
        if (arp_on) src_release(SRC_KEY); else { src_release(SRC_ARP); for (uint32_t i = kh_n; i--;) if (!kh[i].down) kh_remove(i); }
    }
    if (clk_run) { grid_tick = clk_tick; grid_acc = 0; }
    else {
        grid_acc += n << 8;
        while (grid_acc >= tick_frames_q8) { grid_acc -= tick_frames_q8; grid_tick++; }
    }
    if (!run) { arp_grid_last = ~0u; arp_pos = 0; }
    else {
        uint32_t d = rate_div[arp_rate % RATES];
        if (arp_grid_last == ~0u && !clk_run) { grid_tick = 0; grid_acc = 0; }
        uint32_t t = grid_tick / d;
        if (t != arp_grid_last) { arp_grid_last = t; arp_play(); }
    }
    uint32_t sn = seq_n;
    if (!clk_run || !sn) { if (seq_cur >= 0) { seq_cur = -1; src_release(SRC_SEQ); } seq_step_pub = -1; return; }
    uint32_t d = rate_div[seq_rate % RATES], t = clk_tick / d;
    if ((int32_t)t != seq_cur) {
        seq_cur = (int32_t)t;
        uint32_t st = t % sn, c = seq_cnt[st];
        if (!st && seq_again) turn_reset();
        for (uint32_t i = 0; i < c && i < SEQ_POLY; i++) note_start((uint8_t)(200u + i), seq_stepv[st][i], 100, SRC_SEQ, frames_of(d, seq_gate), ENG_TURN);
        seq_step_pub = (int32_t)st;
    }
}

/* ============================================================================================== the engines
 * Each fills a block of `out` (Q14, about 5000 at its loudest); the envelope comes after. */
/* How loud each engine is, Q12, an octave apart from F1 up: measured (tests/sound_check.py) so that the melody has no holes
 * where it changes hands */
static const int16_t level[NENG][7] = {
/*LEV*/
    {1735, 2797, 4315, 4301, 3700, 7000, 5600},
    {6056, 4262, 3127, 2073, 1559, 1301, 1040},
    {2616, 2415, 2060, 1360, 720, 360, 300},
    {7147, 6715, 5450, 3943, 2908, 2225, 1780},
/*END*/
};
static int32_t level_at(uint32_t e, int32_t pitch)
{
    int32_t x = clampi(pitch - 29 * 256, 0, 72 * 256 - 1), i = x / 3072;
    return level[e][i] + (level[e][i + 1] - level[e][i]) * (x - i * 3072) / 3072;
}
static int32_t colour_mod;                      /* the LFO on COLOUR, -Q15 .. Q15 */

static void string_block(voice_t *v, uint32_t vi, int32_t *out, uint32_t n)
{
    int32_t bright = clampi(ek[EN_STRING][1] * 327 + colour_mod / 2, 0, Q15);
    uint32_t dbl = ek[EN_STRING][3], strings = dbl ? 2u : 1u;
    int32_t b = 16384 - ((bright * 15000) >> 15);   /* the loop's low-pass: .5 (dark) .. .04 */
    int32_t p0 = v->pitch;
    while (p0 < 29 * 256) p0 += 3072;           /* (lower than its longest string: an octave up) */
    uint32_t per0 = pitch_period(p0);
    if (v->exc == 1u && !v->t) v->exc = (per0 >> 16) + 2u;
    int32_t ks = lpk_at(23000 + ((bright * 10500) >> 15));   /* (how bright the burst is) */
    /* what is left after one time round: 60 dB down in RING */
    uint32_t ms = time_ms[30u + ek[EN_STRING][0] * 70u / 100u];
    int32_t x = (int32_t)clampi((int32_t)((per0 >> 8) * 20u / ms), 0, 90000);   /* 6.908 x period / (ms x 44.1), Q15 */
    int32_t den = 32768 + x + (int32_t)(((int64_t)x * x) >> 16), g = den > 0 ? (int32_t)(0x40000000u / (uint32_t)den) : 0;
    if (hold_on && v->t > 40u) {                /* HOLD: bowed, just enough to keep it going */
        b = b / 2 + 2600;
        g = 32768 + clampi((52000000 / level_at(EN_STRING, v->pitch) - v->lev) / 8, -200, 420);
    }
    uint32_t sh = 5;                            /* (what keeps the loop from drifting off its middle) */
    while (sh < 15u && (1u << (sh - 5u)) < (per0 >> 16)) sh++;
    uint32_t pick = ((per0 >> 16) * (6u + ek[EN_STRING][2] * 44u / 100u)) / 100u;   /* heard at 6 .. 50 % of the string */
    int32_t peak = 0;
    for (uint32_t s = 0; s < strings; s++) {
        uint32_t per = s ? pitch_period(p0 + 4 + (int32_t)(dbl * 46u / 100u)) : per0;
        int16_t *q = ks_buf[vi][s];
        int32_t d = (int32_t)per - (b << 1);    /* (the low-pass delays by b) */
        uint32_t whole = (uint32_t)d >> 16;
        int32_t fr = d & 65535;
        if (fr < 32768) { fr += 65536; whole--; }   /* the all-pass: .5 .. 1.5 of a frame */
        int32_t fq = fr >> 2, a = (16384 - fq) * 16384 / (16384 + fq);   /* Q14 */
        uint32_t w = v->w, ex = v->exc;
        int32_t lp = v->lp[s], x1 = v->ap[s][0], y1 = v->ap[s][1], dc = v->dc[s], el = v->ex_lp;
        uint32_t rn = v->rnd;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t r = w + KS_LEN - whole;
            if (r >= KS_LEN) r -= KS_LEN;
            int32_t in = q[r];
            int32_t y = x1 + ((a * (in - y1)) >> 14);
            x1 = in; y1 = y;
            int32_t z = y + (((lp - y) * b) >> 15);
            lp = y;
            dc += z - (dc >> sh);
            z = (int32_t)(((int64_t)(z - (dc >> sh)) * g + 16384) >> 15);
            if (ex) { ex--; el += ((((int32_t)rnd_next(&rn) - 32768) / 2 - el) * ks) >> 15; z += el; }
            z = clampi(z, -32000, 32000);
            q[w] = (int16_t)z;
            uint32_t k = w + KS_LEN - pick;
            if (k >= KS_LEN) k -= KS_LEN;
            int32_t o = (z - ((q[k] * 29000) >> 15)) >> 1;
            out[i] += dbl ? (o * 5) >> 3 : o;
            int32_t m = z < 0 ? -z : z;
            if (m > peak) peak = m;
            if (++w == KS_LEN) w = 0;
        }
        v->lp[s] = lp; v->ap[s][0] = x1; v->ap[s][1] = y1; v->dc[s] = dc;
        if (s + 1u == strings) { v->w = w; v->exc = ex; v->ex_lp = el; v->rnd = rn; }
    }
    if (peak > v->lev) v->lev = peak; else v->lev += (peak - v->lev) >> 6;
}

static void brass_block(voice_t *v, int32_t *out, uint32_t n)
{
    int32_t bright = ek[EN_BRASS][0], bite = ek[EN_BRASS][3];
    uint32_t ms = time_ms[20u + ek[EN_BRASS][1] * 50u / 100u];   /* SWELL: 26 ms .. 1.7 s */
    v->sw += (Q15 - v->sw) / (int32_t)(1u + ms * 11u / 12u) + 1;
    if (v->sw > Q15) v->sw = Q15;
    int32_t open = v->sw - mul15(v->sw, v->sw) / 3;
    /* closed: just over the note; open: BRIGHT above it, and higher notes a little less */
    int32_t top = 1700 + bright * 118 + ((colour_mod * 4200) >> 15) + bite * 12;
    if (top < 300) top = 300;
    int32_t cut = v->pitch + 900 + (int32_t)(((int64_t)top * open * 3) >> 16);
    if (cut > 127 * 256) cut = 127 * 256;
    int32_t f = svf_k(cut), q = 30000 - bite * 215;
    if (q > 58000 - f) q = 58000 - f;
    const int16_t *t = &saw_lv[v->row * 1025u];
    uint32_t pa = v->ph[0], pb = v->ph[1], ia = v->inc[0], ib = v->inc[1];
    int32_t lo = v->f[0], ba = v->f[1];
    for (uint32_t i = 0; i < n; i++) {
        pa += ia; pb += ib;
        int32_t in = (wt(t, pa) + wt(t, pb)) >> 1;
        lo += (f * ba) >> 15;
        int32_t hi = in - lo - ((q * ba) >> 15);
        ba = clampi(ba + ((f * hi) >> 15), -60000, 60000);
        out[i] += (lo * 5) >> 3;
    }
    v->ph[0] = pa; v->ph[1] = pb; v->f[0] = lo; v->f[1] = ba;
}

static void voice_block(voice_t *v, int32_t *out, uint32_t n)
{
    int32_t vw = clampi(ek[EN_VOICE][0] * 1311 + ((colour_mod * 40000) >> 15), 0, 4 * 32768 - 1);   /* A E I O U */
    int32_t size = 1500 - ek[EN_VOICE][1] * 30, breath = ek[EN_VOICE][2];
    uint32_t vi = (uint32_t)vw >> 15;
    int32_t vf = vw & 32767, f[3], a[3];
    for (uint32_t k = 0; k < 3u; k++) {
        const int16_t *p = &vowel_p[vi * 3u + k], *l = &vowel_a[vi * 3u + k];
        int32_t fp = p[0] + (((p[3] - p[0]) * vf) >> 15) + size;
        if (!k && fp < v->pitch + 128) fp = v->pitch + 128;   /* (a singer moves the first formant up with the note) */
        f[k] = clampi(svf_k(fp), 60, 21000);
        a[k] = l[0] + (((l[3] - l[0]) * vf) >> 15);
    }
    static const int32_t q[3] = {5600, 3600, 3000};
    const int16_t *t = &saw_lv[v->row * 1025u];
    uint32_t pa = v->ph[0], ia = v->inc[0], pb = v->ph[1], ib = v->inc[1], rn = v->rnd;
    int32_t *s = v->f, l0 = s[0], b0 = s[1], l1 = s[2], b1 = s[3], l2 = s[4], b2 = s[5];
    int32_t dry = 32767 - breath * 230, wet = breath * 120;
    for (uint32_t i = 0; i < n; i++) {
        pa += ia; pb += ib;
        int32_t in = (((wt(t, pa) + wt(t, pb)) >> 1) * dry + ((int32_t)rnd_next(&rn) - 32768) * wet) >> 15, h;
        l0 += (f[0] * b0) >> 15; h = in - l0 - ((q[0] * b0) >> 15); b0 += (f[0] * h) >> 15;
        l1 += (f[1] * b1) >> 15; h = in - l1 - ((q[1] * b1) >> 15); b1 += (f[1] * h) >> 15;
        l2 += (f[2] * b2) >> 15; h = in - l2 - ((q[2] * b2) >> 15); b2 += (f[2] * h) >> 15;
        b0 = clampi(b0, -100000, 100000); b1 = clampi(b1, -100000, 100000); b2 = clampi(b2, -100000, 100000);
        int32_t o = ((((b0 * q[0]) >> 15) * a[0]) >> 15) + ((((b1 * q[1]) >> 15) * a[1]) >> 14) + ((((b2 * q[2]) >> 15) * a[2]) >> 13);
        out[i] += o * 2;
    }
    s[0] = l0; s[1] = b0; s[2] = l1; s[3] = b1; s[4] = l2; s[5] = b2;
    v->ph[0] = pa; v->ph[1] = pb; v->rnd = rn;
}

static void chip_block(voice_t *v, int32_t *out, uint32_t n)
{
    uint32_t wave = ek[EN_CHIP][0], cr = ek[EN_CHIP][2];
    const int16_t *t = &saw_lv[v->row * 1025u];
    uint32_t pa = v->ph[0], ia = v->inc[0];
    static const uint32_t duty[3] = {0x20000000u, 0x40000000u, 0x80000000u};
    uint32_t du = duty[wave < 3u ? wave : 2u];
    if (wave < 3u) du += (uint32_t)((colour_mod >> 3) * 0x20000);
    /* CRUSH: fewer samples (44.1 kHz down to 2.7) and fewer bits */
    uint32_t hold = 65536u + cr * cr * 100u;
    int32_t mask = cr ? ~((1 << (3u + cr * 8u / 100u)) - 1) : ~0;
    int32_t k = v->keep, lf = v->f[0];
    uint32_t c = v->crush, rn = v->rnd;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t was = pa;
        pa += ia;
        int32_t o;
        if (wave < 3u) o = (wt(t, pa) - wt(t, pa + du)) >> 1;
        else if (wave == CW_TRI) { int32_t u = (int32_t)(pa >> 27); o = (u < 16 ? u * 2 - 15 : 47 - u * 2) * 730; }
        else { if ((was ^ pa) >> 28) lf = (int32_t)rnd_next(&rn) & 0x8000 ? 7200 : -7200; o = lf; }
        c += 65536u;
        if (c >= hold) { c -= hold; if (c >= hold) c = 0; k = o & mask; }
        out[i] += (k * 3) >> 2;
    }
    v->ph[0] = pa; v->keep = k; v->crush = c; v->rnd = rn; v->f[0] = lf;
}

/* ================================================================================================ the block */
static void load_step(uint32_t voices)          /* (the interrupt itself: short of time, fewer voices) */
{
    for (uint32_t i = voices; i < nv_now; i++) if (vo[i].on) voice_drop(&vo[i]);
    nv_now = voices;
}
#include "hall.h"
static int32_t out_dc[2], lim_env;
static uint32_t prev_hold;
/* the RESONATOR and the ECHO run at half the rate */
#define RES_N 4u
#define RES_LEN 512u
#define ECHO_LEN 26000u
static int16_t res_buf[RES_N][RES_LEN] POOL, echo_buf[ECHO_LEN] POOL;
static int32_t res_lp[RES_N], half_in, res_o[2], echo_o[2], echo_lp, echo_hp, echo_mix, res_mix, echo_at;
static uint32_t half, res_w, echo_w, res_seq = ~0u;
static uint32_t res_per[RES_N];                 /* Q16 */
static int32_t t_lp[2];

static void hocket_block(int32_t *out, uint32_t frames)
{
    if (t_seen != turn_restart) { t_seen = turn_restart; turn_reset(); }
    while (nq_r != nq_w) {                      /* ---- the events from the main loop */
        nev_t e = nq[nq_r % NQ];
        nq_r++;
        if (e.type == EV_ON) key_on(e.note, e.step, e.vel, e.eng); else if (e.type == EV_OFF) key_off(e.note); else keys_all_off();
    }
    if (prev_hold && !hold_on) {                /* HOLD let go: the kept notes end */
        for (uint32_t i = 0; i < NV; i++) vo[i].held = 0;
        for (uint32_t i = kh_n; i--;) if (!kh[i].down) kh_remove(i);
    }
    prev_hold = hold_on;
    const uint8_t hall_on = hall_begin_block();
    if (res_seq != tune_seq) {                  /* the four strings of the RESONATOR: the KEY, about its fifth, its octave, its third */
        res_seq = tune_seq;
        static const int8_t at[RES_N] = {0, 14, 24, 32};   /* (half semitones) */
        for (uint32_t i = 0; i < RES_N; i++) res_per[i] = pitch_period(step_pitch(scale_near(0, at[i]))) >> 1;
    }

    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        grid_block(n);

        /* ---- the LFO */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        lfo_walk_block(n);
        int32_t lv = lfo_value(lfo_ph), lfo = lfo_on_now ? mul15(lv, lfo_depth_q15) : 0;
        lfo_now_pub = lv;
        uint32_t tgt = (uint32_t)lfo_target;
        int32_t bend = tgt == LT_PITCH ? (lfo * 512) >> 15 : 0;
        colour_mod = tgt == LT_COLOUR ? lfo : 0;
        int32_t vol = tgt == LT_VOLUME ? Q15 - (mul15(Q15 - lv, lfo_on_now ? lfo_depth_q15 : 0) >> 1) : Q15;

        /* ---- the voices */
        int32_t mixl[SUB] = {0}, mixr[SUB] = {0};
        for (uint32_t i = 0; i < NV; i++) {
            voice_t *v = &vo[i];
            v_on_pub[i] = v->on && v->envq > 1 << 21;
            v_eng_pub[i] = v->eng;
            if (!v->on) continue;
            uint32_t e = v->eng;
            if (v->left > 0 && (v->left -= (int32_t)n) <= 0) { v->left = 0; v->gate = 0; }

            /* the envelope. With HOLD on, one that would die away stays at a third */
            if (v->gate || v->held) {
                int32_t su = e_sus[e];
                if (hold_on && v->src == SRC_KEY && su < 11000) su = 11000;
                if (!v->stage) { v->envq = v->envq > (1 << 30) - e_atk[e] ? 1 << 30 : v->envq + e_atk[e]; if (v->envq == 1 << 30) v->stage = 1; }
                else { int32_t sq = su << 15; v->envq = sq + (int32_t)(((int64_t)(v->envq - sq) * e_dec[e]) >> 24); }
            } else { v->envq = (int32_t)(((int64_t)v->envq * e_rel[e]) >> 24); if (v->envq < 1 << 19) v->envq = 0; }

            /* its pitch */
            if (v->seq != tune_seq) {
                v->seq = tune_seq;
                v->tr[0] = step_pitch(v->step);
                static const uint8_t cnt[TRILLS] = {1, 2, 2, 3, 4};
                static const uint8_t at[TRILLS][4] = {{0}, {0, 24}, {0, 14}, {0, 7, 14}, {0, 7, 14, 21}};
                uint32_t tr = ek[EN_CHIP][3] % TRILLS;
                v->ntr = e == EN_CHIP ? cnt[tr] : 1;
                for (uint32_t k = 1; k < v->ntr; k++) v->tr[k] = step_pitch(scale_near(v->step, at[tr][k]));
            }
            int32_t p = v->tr[0] + bend, det = 0;
            if (e == EN_CHIP) {
                p = v->tr[v->t / 46u % v->ntr] + bend;   /* (60 a second) */
                int32_t sl = (ek[EN_CHIP][1] - 50) * 123;   /* SLIDE: from up to two octaves under or over, in ~60 ms */
                int32_t left = v->t < 200u ? sl : 0;
                for (uint32_t k = v->t / 12u; k && left; k--) left = left * 5 / 8;
                p += left;
            } else if (e == EN_VOICE) {
                int32_t dep = v->t < 700u ? (int32_t)v->t * 46 : Q15;   /* VIBRATO comes in over a quarter of a second */
                p += (mul15(sinq(v->t * 8570000u + (v->age << 29)), dep) * (ek[EN_VOICE][3] * 130 / 100)) >> 15;
                det = 9;
            } else if (e == EN_BRASS) det = ek[EN_BRASS][2] * 52 / 100;
            v->pitch = p;
            v->inc[0] = pitch_inc(p - det);
            v->inc[1] = pitch_inc(p + det);
            uint32_t l = 0;
            while (l < NLV - 1u && v->inc[0] > (7600000u << l)) l++;   /* (256 harmonics up to 78 Hz) */
            v->row = (uint8_t)l;

            int32_t o[SUB] = {0};
            switch (e) {
            case EN_STRING: string_block(v, i, o, n); break;
            case EN_BRASS: brass_block(v, o, n); break;
            case EN_VOICE: voice_block(v, o, n); break;
            default: chip_block(v, o, n); break;
            }
            v->t++;
            int32_t lvl = level_at(e, v->tr[0]);
            int32_t a1 = mul15(mul15(v->envq >> 15, v->vel), vol), a0 = v->t == 1u && e_atk[e] > 1 << 27 ? a1 : v->amp, ad = (a1 - a0) / (int32_t)SUB;
            v->amp = a1;
            int32_t pan = e_pan[e], gl = pan > 0 ? Q15 - pan : Q15, gr = pan < 0 ? Q15 + pan : Q15, peak = 0, s = 0;
            for (uint32_t k = 0; k < n; k++) {
                a0 += ad;
                s = (((o[k] * lvl) >> 12) * (a0 >> 1)) >> 14;
                mixl[k] += (s * (gl >> 1)) >> 14;
                mixr[k] += (s * (gr >> 1)) >> 14;
                int32_t m = s < 0 ? -s : s;
                if (m > peak) peak = m;
            }
            v->last = s;
            if (!v->envq) { voice_drop(v); continue; }
            v->quiet = v->stage && peak < 6 ? v->quiet + 1 : 0;   /* (a string that has rung out gives its voice back) */
            if (v->quiet > 500) v->on = 0;
        }

        /* ---- everything together */
        int32_t tq = clampi(tone_q15 + (tgt == LT_TONE ? lfo : 0), -Q15, Q15);
        int32_t glow = tq > 0 ? 4096 - ((tq * 2300) >> 15) : 4096 + ((-tq * 700) >> 15), ghigh = tq > 0 ? 4096 + ((tq * 4600) >> 15) : 4096 - ((-tq * 3800) >> 15);
        int32_t rt = reso_q15, et = echo_q15, efb = (et * 24000) >> 15;
        int32_t rg = 31300 + ((rt * 1250) >> 15), el = (int32_t)echo_len;
        for (uint32_t s = 0; s < n; s++) {
            pop_l -= pop_l / 64 + (pop_l > 0) - (pop_l < 0);
            pop_r -= pop_r / 64 + (pop_r > 0) - (pop_r < 0);
            int32_t x[2] = {((mixl[s] + pop_l) * 5) >> 3, ((mixr[s] + pop_r) * 5) >> 3};   /* (room for chords) */
            for (uint32_t k = 0; k < 2u; k++) {  /* TONE: a tilt around 900 Hz */
                t_lp[k] += ((x[k] - t_lp[k]) * 3940) >> 15;
                x[k] = (t_lp[k] * glow + (x[k] - t_lp[k]) * ghigh) >> 12;
            }
            int32_t mono = (x[0] + x[1]) >> 1;

            /* ---- RESONATOR, ECHO: every second frame, smoothed between */
            res_mix += (rt - res_mix) >> 8;
            echo_mix += (et - echo_mix) >> 8;
            int32_t rs, es;
            half ^= 1u;
            if (half) half_in = mono;
            else {
                int32_t in = (half_in + mono) >> 1, sum = 0;
                res_o[0] = res_o[1];
                if (res_mix > 60) {
                    for (uint32_t k = 0; k < RES_N; k++) {
                        uint32_t d = res_per[k] - 20300u, w0 = d >> 16;
                        int32_t fr = (int32_t)(d >> 1 & 32767u);
                        int32_t a = res_buf[k][(res_w - w0) & (RES_LEN - 1u)], c = res_buf[k][(res_w - w0 - 1u) & (RES_LEN - 1u)];
                        int32_t y = a + (((c - a) * fr) >> 15);
                        res_lp[k] += ((y - res_lp[k]) * 25000) >> 15;
                        res_buf[k][res_w & (RES_LEN - 1u)] = (int16_t)clampi((in >> 4) + ((res_lp[k] * rg) >> 15), -32000, 32000);
                        sum += k & 1u ? -y : y;
                    }
                    res_w++;
                }
                res_o[1] = sum;
                echo_o[0] = echo_o[1];
                /* (a new TEMPO glides the echo to its new length) */
                if (!echo_at) echo_at = el << 6;
                echo_at += clampi((el << 6) - echo_at, -24, 24);
                uint32_t eq = (uint32_t)echo_at, ew = eq >> 6;
                uint32_t r0 = (echo_w + ECHO_LEN - ew) % ECHO_LEN, r1 = r0 ? r0 - 1u : ECHO_LEN - 1u;
                int32_t ea = echo_buf[r0], y = ea + (((echo_buf[r1] - ea) * (int32_t)(eq & 63u)) >> 6);
                echo_lp += ((y - echo_lp) * 17000) >> 15;
                echo_hp += (echo_lp - (echo_hp >> 7));
                int32_t yy = echo_lp - (echo_hp >> 7);
                echo_buf[echo_w] = (int16_t)clampi((in + (int32_t)(((int64_t)sum * res_mix) >> 16)) * (et ? 1 : 0) + ((yy * efb) >> 15), -32000, 32000);
                if (++echo_w == ECHO_LEN) echo_w = 0;
                echo_o[1] = yy;
            }
            rs = half ? (res_o[0] + res_o[1]) >> 1 : res_o[1];
            es = half ? (echo_o[0] + echo_o[1]) >> 1 : echo_o[1];
            int32_t wet = (int32_t)(((int64_t)rs * res_mix) >> 16) + (int32_t)(((int64_t)es * echo_mix * 3) >> 17);

            int32_t hl = 0, hr = 0;
            if (hall_on) {
                hall_render(clampi(mono + wet, -32000, 32000), &hl, &hr);
                hl = (int32_t)(((int64_t)hl * hall.mix) >> 15);
                hr = (int32_t)(((int64_t)hr * hall.mix) >> 15);
            }
            int32_t v2[2] = {x[0] + wet + hl, x[1] + wet + hr}, pk = 0;

            /* ---- the DC blocker and the limiter: under LIM_T it touches nothing */
            for (uint32_t k = 0; k < 2u; k++) {
                int32_t v = clampi(v2[k], -200000, 200000);
                out_dc[k] += v - (out_dc[k] >> 10);
                v -= out_dc[k] >> 10;
                v2[k] = v;
                if (v < 0) v = -v;
                if (v > pk) pk = v;
            }
            if (pk > lim_env) lim_env += (pk - lim_env) >> 3; else lim_env -= lim_env >> 13;
            int32_t lg = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
            for (uint32_t k = 0; k < 2u; k++) out[2u * (b + s) + k] += clampi(mul15(v2[k], lg), -LIM_CEIL, LIM_CEIL);
        }
        static uint32_t win;
        win += n;
        if (win >= 2048u) {
            win = 0;
            out_lev_pub = lim_env;
            lim_pub = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
        }
    }
    next_pub = !turns[t_next] ? turn_step(t_next, 1) : t_next;
    last_pub = t_last;
}
