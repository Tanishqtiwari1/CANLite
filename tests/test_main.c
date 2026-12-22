/*
 * test_main.c - Unit tests. No framework: CHECK() records failures and the
 * process exits non-zero if any check failed, which is all `make test` and
 * CI need.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "can_frame.h"
#include "can_ring_buffer.h"
#include "can_signal.h"
#include "dashboard.h"
#include "e2e.h"
#include "engine_msg.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                  \
    } while (0)

#define CHECK_NEAR(a, b, tol) CHECK(fabs((double)(a) - (double)(b)) <= (tol))

#define RUN(test)                                                          \
    do {                                                                   \
        int before = g_failures;                                           \
        test();                                                            \
        printf("%s %s\n", (g_failures == before) ? "PASS" : "FAIL", #test); \
    } while (0)

/* ------------------------------------------------------------ CRC / E2E */

static void test_crc8_check_value(void)
{
    const uint8_t msg[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(crc8_sae_j1850(msg, sizeof(msg)) == 0x4Bu);  /* published value */
    CHECK(crc8_sae_j1850(NULL, 0u) == 0x00u);          /* 0xFF ^ 0xFF */
}

static can_frame_t make_frame(uint8_t counter)
{
    engine_data_t d = {1500.0, 85.0, 25.0, 100.0};
    can_frame_t f;
    engine_msg_encode(&f, &d, counter);
    return f;
}

static void test_e2e_counter_sequence(void)
{
    e2e_receiver_t rx;
    e2e_receiver_init(&rx, 2u);

    can_frame_t f = make_frame(14u);
    CHECK(e2e_check(&rx, &f) == E2E_INITIAL);
    f = make_frame(15u);
    CHECK(e2e_check(&rx, &f) == E2E_OK);
    f = make_frame(0u);                          /* 15 -> 0 wraps */
    CHECK(e2e_check(&rx, &f) == E2E_OK);
    CHECK(e2e_check(&rx, &f) == E2E_REPEATED);   /* same frame again */
    f = make_frame(2u);                          /* 1 lost */
    CHECK(e2e_check(&rx, &f) == E2E_OK_SOME_LOST);
    f = make_frame(7u);                          /* 4 lost */
    CHECK(e2e_check(&rx, &f) == E2E_WRONG_SEQUENCE);
    f = make_frame(8u);                          /* resynchronised */
    CHECK(e2e_check(&rx, &f) == E2E_OK);
}

static void test_e2e_detects_every_single_bit_error(void)
{
    /* Flip each of the 64 payload bits in turn: every one must be caught. */
    int caught = 0;
    for (int bit = 0; bit < 64; bit++) {
        e2e_receiver_t rx;
        e2e_receiver_init(&rx, 2u);
        can_frame_t f = make_frame(3u);
        f.data[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        if (e2e_check(&rx, &f) == E2E_WRONG_CRC) {
            caught++;
        }
    }
    CHECK(caught == 64);
}

static void test_e2e_wrong_id_fails_crc(void)
{
    e2e_receiver_t rx;
    e2e_receiver_init(&rx, 2u);
    can_frame_t f = make_frame(1u);
    f.id = 0x101u;               /* same payload, different Data ID */
    CHECK(e2e_check(&rx, &f) == E2E_WRONG_CRC);
}

/* -------------------------------------------------------------- signals */

static void test_intel_pack_crosses_bytes(void)
{
    const can_signal_t s = {"s", 16, 16, CAN_BYTE_ORDER_INTEL, false,
                            1.0, 0.0, 0.0, 65535.0};
    uint8_t d[8] = {0};
    can_signal_pack_raw(d, &s, 0x1234u);
    CHECK(d[2] == 0x34u);        /* little endian: low byte first */
    CHECK(d[3] == 0x12u);
    CHECK(can_signal_unpack_raw(d, &s) == 0x1234u);
}

static void test_motorola_pack(void)
{
    /* 16-bit big endian signal at the start of the frame */
    const can_signal_t be16 = {"be16", 7, 16, CAN_BYTE_ORDER_MOTOROLA, false,
                               1.0, 0.0, 0.0, 65535.0};
    uint8_t d[8] = {0};
    can_signal_pack_raw(d, &be16, 0x1234u);
    CHECK(d[0] == 0x12u);        /* big endian: high byte first */
    CHECK(d[1] == 0x34u);
    CHECK(can_signal_unpack_raw(d, &be16) == 0x1234u);

    /* 12-bit signal: MSB at bit 55, i.e. all of byte 6 + top nibble of 7 */
    uint8_t e[8] = {0};
    can_signal_pack_raw(e, &SIG_ENGINE_TORQUE, 0xABCu);
    CHECK(e[6] == 0xABu);
    CHECK(e[7] == 0xC0u);
    CHECK(can_signal_unpack_raw(e, &SIG_ENGINE_TORQUE) == 0xABCu);
}

static void test_pack_keeps_neighbour_bits(void)
{
    const can_signal_t nib = {"nib", 8, 4, CAN_BYTE_ORDER_INTEL, false,
                              1.0, 0.0, 0.0, 15.0};
    uint8_t d[8];
    memset(d, 0xFF, sizeof(d));
    can_signal_pack_raw(d, &nib, 0x0u);
    CHECK(d[1] == 0xF0u);        /* only the low nibble was cleared */
    CHECK(d[0] == 0xFFu && d[2] == 0xFFu);
    can_signal_pack_raw(d, &nib, 0x1Fu);  /* extra bits are ignored */
    CHECK(d[1] == 0xFFu);
}

static void test_sign_extend(void)
{
    CHECK(can_signal_sign_extend(0xFFFu, 12u) == -1);
    CHECK(can_signal_sign_extend(0x800u, 12u) == -2048);
    CHECK(can_signal_sign_extend(0x7FFu, 12u) == 2047);
    CHECK(can_signal_sign_extend(0x80u, 8u) == -128);
}

static void test_encode_decode_and_clamp(void)
{
    uint8_t d[8] = {0};

    can_signal_encode(d, &SIG_ENGINE_TORQUE, -50.5);
    CHECK_NEAR(can_signal_decode(d, &SIG_ENGINE_TORQUE), -50.5, 1e-9);
    can_signal_encode(d, &SIG_ENGINE_TORQUE, 5000.0);    /* above max */
    CHECK_NEAR(can_signal_decode(d, &SIG_ENGINE_TORQUE), 1023.5, 1e-9);
    can_signal_encode(d, &SIG_ENGINE_TORQUE, -5000.0);   /* below min */
    CHECK_NEAR(can_signal_decode(d, &SIG_ENGINE_TORQUE), -1024.0, 1e-9);

    can_signal_encode(d, &SIG_THROTTLE, 150.0);
    CHECK_NEAR(can_signal_decode(d, &SIG_THROTTLE), 100.0, 1e-9);
    can_signal_encode(d, &SIG_COOLANT_TEMP, -40.0);
    CHECK(d[4] == 0u);                                   /* raw = 0 */
    CHECK_NEAR(can_signal_decode(d, &SIG_COOLANT_TEMP), -40.0, 1e-9);
}

static void test_signal_fits(void)
{
    const can_signal_t over = {"over", 60, 8, CAN_BYTE_ORDER_INTEL, false,
                               1.0, 0.0, 0.0, 255.0};
    const can_signal_t empty = {"empty", 0, 0, CAN_BYTE_ORDER_INTEL, false,
                                1.0, 0.0, 0.0, 0.0};
    CHECK(!can_signal_fits(&over, 8u));    /* runs past bit 63 */
    CHECK(!can_signal_fits(&empty, 8u));
    CHECK(can_signal_fits(&SIG_ENGINE_TORQUE, 8u));
    CHECK(!can_signal_fits(&SIG_ENGINE_TORQUE, 7u));  /* needs byte 7 */
    CHECK(can_signal_fits(&SIG_ENGINE_SPEED, 4u));
    CHECK(!can_signal_fits(&SIG_COOLANT_TEMP, 4u));
}

static void test_engine_msg_roundtrip(void)
{
    engine_data_t in = {2345.25, 93.0, 42.4, -123.5};
    engine_data_t out;
    can_frame_t f;
    engine_msg_encode(&f, &in, 9u);
    engine_msg_decode(&f, &out);

    CHECK(f.id == ENGINE_MSG_ID && f.dlc == ENGINE_MSG_DLC);
    CHECK_NEAR(out.rpm, in.rpm, SIG_ENGINE_SPEED.factor / 2.0);
    CHECK_NEAR(out.coolant_c, in.coolant_c, SIG_COOLANT_TEMP.factor / 2.0);
    CHECK_NEAR(out.throttle_pct, in.throttle_pct, SIG_THROTTLE.factor / 2.0);
    CHECK_NEAR(out.torque_nm, in.torque_nm, SIG_ENGINE_TORQUE.factor / 2.0);
    CHECK((f.data[E2E_COUNTER_BYTE] & E2E_COUNTER_MASK) == 9u);
}

/* ---------------------------------------------------------- ring buffer */

static void test_ring_buffer_fifo_and_full(void)
{
    static can_ring_buffer_t rb;
    can_frame_t f = {0};
    can_frame_t out;

    can_rb_init(&rb);
    CHECK(can_rb_is_empty(&rb));
    CHECK(!can_rb_pop(&rb, &out));

    for (uint32_t i = 0u; i < CAN_RB_CAPACITY; i++) {
        f.id = i;
        CHECK(can_rb_push(&rb, &f));
    }
    CHECK(can_rb_is_full(&rb));
    f.id = 999u;
    CHECK(!can_rb_push(&rb, &f));          /* 17th frame is dropped */
    CHECK(rb.overflows == 1u);

    for (uint32_t i = 0u; i < CAN_RB_CAPACITY; i++) {
        CHECK(can_rb_pop(&rb, &out));
        CHECK(out.id == i);                /* oldest first */
    }
    CHECK(can_rb_is_empty(&rb));
}

static void test_ring_buffer_counter_overflow(void)
{
    static can_ring_buffer_t rb;
    can_frame_t f = {0};
    can_frame_t out;

    can_rb_init(&rb);
    rb.head = rb.tail = UINT32_MAX - 2u;   /* counters about to wrap */
    for (uint32_t i = 0u; i < 6u; i++) {
        f.id = 0x200u + i;
        CHECK(can_rb_push(&rb, &f));
    }
    CHECK(can_rb_count(&rb) == 6u);        /* head has wrapped past 0 */
    for (uint32_t i = 0u; i < 6u; i++) {
        CHECK(can_rb_pop(&rb, &out));
        CHECK(out.id == 0x200u + i);
    }
    CHECK(can_rb_is_empty(&rb));
}

/* ------------------------------------------------------------ dashboard */

static void test_dashboard_timeout_and_recovery(void)
{
    static dashboard_t dash;
    dashboard_init(&dash, 30u, 2u);

    can_frame_t f = make_frame(0u);
    CHECK(dashboard_on_frame(&dash, &f, NULL));
    CHECK_NEAR(dash.data.rpm, 1500.0, 0.125);

    CHECK(!dashboard_tick(&dash, 10u));
    CHECK(!dashboard_tick(&dash, 10u));
    CHECK(dashboard_tick(&dash, 10u));     /* 30 ms without a valid frame */
    CHECK(dash.timed_out && dash.timeouts == 1u);
    CHECK_NEAR(dash.data.rpm, 0.0, 1e-9);  /* fail-safe value */
    CHECK(!dashboard_tick(&dash, 10u));    /* reported only once */

    f = make_frame(1u);
    CHECK(dashboard_on_frame(&dash, &f, NULL));
    CHECK(!dash.timed_out);
    CHECK_NEAR(dash.data.rpm, 1500.0, 0.125);
}

static void test_dashboard_rejects_bad_frames(void)
{
    static dashboard_t dash;
    e2e_status_t st = E2E_OK;
    dashboard_init(&dash, 30u, 2u);

    can_frame_t good = make_frame(0u);
    CHECK(dashboard_on_frame(&dash, &good, &st) && st == E2E_INITIAL);

    can_frame_t bad = make_frame(1u);
    bad.data[2] ^= 0x01u;
    CHECK(!dashboard_on_frame(&dash, &bad, &st) && st == E2E_WRONG_CRC);
    CHECK_NEAR(dash.data.rpm, 1500.0, 0.125);   /* old value kept */

    can_frame_t other = make_frame(1u);
    other.id = 0x2AAu;
    st = E2E_OK;
    CHECK(!dashboard_on_frame(&dash, &other, &st));
    CHECK(st == E2E_OK);                        /* left unchanged */
    CHECK(dash.ignored_ids == 1u);
    CHECK(dash.status_count[E2E_WRONG_CRC] == 1u);
}

int main(void)
{
    RUN(test_crc8_check_value);
    RUN(test_e2e_counter_sequence);
    RUN(test_e2e_detects_every_single_bit_error);
    RUN(test_e2e_wrong_id_fails_crc);
    RUN(test_intel_pack_crosses_bytes);
    RUN(test_motorola_pack);
    RUN(test_pack_keeps_neighbour_bits);
    RUN(test_sign_extend);
    RUN(test_encode_decode_and_clamp);
    RUN(test_signal_fits);
    RUN(test_engine_msg_roundtrip);
    RUN(test_ring_buffer_fifo_and_full);
    RUN(test_ring_buffer_counter_overflow);
    RUN(test_dashboard_timeout_and_recovery);
    RUN(test_dashboard_rejects_bad_frames);

    printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return (g_failures == 0) ? 0 : 1;
}
