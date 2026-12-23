/* SPDX-License-Identifier: GPL-3.0-only */
/* The turn: with every ORDER and every setting of TURNS, only engines that have turns play, each one its number in a row,
 * and what the screen shows as NEXT is what plays next. STAY. The factory sounds: every value in its range. */
#define main fw_main
#include "../firmware/src/dinghy.c"
#undef main
static uint32_t bad;
#define CHECK(c, ...) do { if (!(c) && bad++ < 8u) { printf("  "); printf(__VA_ARGS__); printf("\n"); } } while (0)
int main(void)
{
    uint32_t n = 0;
    for (uint32_t code = 1; code < 625u; code++) {
        uint8_t t[4] = {code % 5u, code / 5u % 5u, code / 25u % 5u, code / 125u};
        uint32_t live = 0;
        for (uint32_t i = 0; i < 4u; i++) { turns[i] = t[i]; live += t[i] != 0; }
        for (uint32_t o = 0; o < OR_PITCH; o++) {
            order_now = (uint8_t)o;
            turn_reset();
            uint32_t run = 0, seen = 0;
            int32_t was = -1;
            for (uint32_t k = 0; k < 200u; k++) {
                uint8_t next = t_next, e = turn_take(60 * 256);
                n++;
                CHECK(next == e, "%u%u%u%u order %u: NEXT said %u, %u played", t[0], t[1], t[2], t[3], o, next, e);
                CHECK(t[e], "%u%u%u%u order %u: %u has no turns", t[0], t[1], t[2], t[3], o, e);
                if (was >= 0 && e != was) { CHECK(run == t[was], "%u%u%u%u order %u: %d had %u in a row", t[0], t[1], t[2], t[3], o, (int)was, run); run = 0; }
                if (o == OR_FORWARD && was >= 0 && e != was) for (uint32_t i = (uint32_t)was + 1u; i % 4u != e; i++) CHECK(!t[i % 4u], "order FORWARD skipped %u", i % 4u);
                run++;
                was = e;
                seen |= 1u << e;
            }
            for (uint32_t i = 0; i < 4u; i++) CHECK(!t[i] || seen >> i & 1u, "%u%u%u%u order %u: %u never played", t[0], t[1], t[2], t[3], o, i);
            CHECK(live > 1u || seen == 1u << was, "one engine alone");
        }
        order_now = OR_PITCH;
        int32_t last = -1;
        for (int32_t p = 20; p < 90; p++) { uint8_t e = turn_take(p * 256); CHECK(t[e] && e >= last, "BY PITCH goes back or plays a silent one"); last = e; }
    }
    /* one chord of three, FORWARD, all four: the fifth chord is the first again */
    for (uint32_t i = 0; i < 4u; i++) turns[i] = 1;
    order_now = OR_FORWARD;
    turn_reset();
    uint8_t c[5][3];
    for (uint32_t k = 0; k < 5u; k++) for (uint32_t i = 0; i < 3u; i++) c[k][i] = turn_take(0);
    CHECK(c[0][0] == c[4][0] && c[0][1] == c[4][1] && c[0][2] == c[4][2] && c[1][0] == 3 && c[2][0] == 2 && c[3][0] == 1, "the chord's round");
    stay_on = 1;
    uint8_t s = t_last;
    for (uint32_t k = 0; k < 9u; k++) CHECK(turn_take(0) == s, "STAY moved on");
    stay_on = 0;
    /* the SEQ: keys held together are one step, SEL a rest, never more than 32 steps of four */
    rec_fresh = 1;
    seq_record(60); seq_record(64); seq_record(67); rec_open = 0;
    seq_rest();
    seq_record(72); rec_open = 0;
    CHECK(seq.n == 3 && seq.cnt[0] == 3 && seq.cnt[1] == 0 && seq.cnt[2] == 1 && seq.note[0][1] == 64 && seq.note[2][0] == 72, "SEQ: chord, rest, note");
    for (uint32_t k = 0; k < 300u; k++) { seq_record((uint8_t)(40u + k % 60u)); if (k % 7u == 6u) rec_open = 0; }
    CHECK(seq.n == SEQ_MAX && seq_ok(&seq), "SEQ: full");
    for (uint32_t p = 0; p < FACTORY; p++) {
        uint32_t sum = 0;
        for (uint32_t i = 0; i < NPARAM; i++) { pdef_t d = pdef(i); CHECK(factory[p].v[i] >= d.lo && factory[p].v[i] <= d.hi, "%s: value %u out of range", factory[p].name, i); }
        for (uint32_t i = 0; i < 4u; i++) sum += factory[p].v[i];
        CHECK(sum, "%s: nobody plays", factory[p].name);
    }
    printf("%u notes, %u wrong\n", n, bad);
    return bad != 0;
}
