/*
 * main.c - Simulates an engine ECU and a dashboard ECU on one CAN bus.
 *
 * Every 10 ms tick:
 *   1. the engine ECU builds an EngineData frame and puts it on the "bus"
 *      (the dashboard's RX ring buffer, as a CAN RX interrupt would);
 *   2. the dashboard's task drains the ring buffer and checks each frame;
 *   3. the dashboard's timeout supervision advances by 10 ms.
 *
 * Every frame put on the bus is printed to stdout in candump log format,
 *   (0.010000) vcan0 100#1B01A00C3C28FC00
 * so tools/check_log.py (or real SocketCAN tools) can analyse it.
 * Events and the summary go to stderr.
 *
 * With -f, a fixed fault script injects one of each failure:
 *   tick 20      one bit flipped after the CRC was added   -> WRONG_CRC
 *   tick 35      frame lost on the bus                     -> OK_SOME_LOST
 *   tick 50      frame transmitted twice                   -> REPEATED
 *   tick 60      sender's counter jumps by 5               -> WRONG_SEQUENCE
 *   ticks 70-74  sender silent for 50 ms                   -> timeout
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "can_frame.h"
#include "can_ring_buffer.h"
#include "dashboard.h"
#include "e2e.h"
#include "engine_msg.h"

#define RX_TIMEOUT_MS   30u  /* 3 missed periods */
#define E2E_MAX_DELTA   2u   /* accept one lost frame in a row */

typedef enum {
    FAULT_NONE,
    FAULT_CORRUPT,
    FAULT_DROP,
    FAULT_REPEAT,
    FAULT_COUNTER_JUMP,
    FAULT_SILENT
} fault_t;

static fault_t fault_for_tick(uint32_t tick)
{
    switch (tick) {
    case 20u: return FAULT_CORRUPT;
    case 35u: return FAULT_DROP;
    case 50u: return FAULT_REPEAT;
    case 60u: return FAULT_COUNTER_JUMP;
    default:  break;
    }
    return (tick >= 70u && tick <= 74u) ? FAULT_SILENT : FAULT_NONE;
}

/* Deterministic, made-up engine behaviour: a slow rev up and down. */
static engine_data_t engine_model(uint32_t tick)
{
    uint32_t phase = tick % 200u;
    uint32_t tri = (phase < 100u) ? phase : (200u - phase);  /* 0..100 */
    uint32_t warm = 20u + tick / 4u;

    engine_data_t d;
    d.rpm = 800.0 + (double)tri * 24.0;          /* 800..3200 rpm */
    d.throttle_pct = (double)tri;                /* 0..100 % */
    d.coolant_c = (double)((warm > 90u) ? 90u : warm);
    d.torque_nm = -50.0 + (double)tri * 3.0;     /* -50..250 Nm */
    return d;
}

static void log_frame(uint32_t time_ms, const can_frame_t *f)
{
    printf("(%u.%06u) vcan0 %03X#", (unsigned)(time_ms / 1000u),
           (unsigned)((time_ms % 1000u) * 1000u), (unsigned)f->id);
    for (uint8_t i = 0u; i < f->dlc; i++) {
        printf("%02X", f->data[i]);
    }
    printf("\n");
}

static void bus_send(can_ring_buffer_t *bus, uint32_t time_ms,
                     const can_frame_t *f, bool quiet)
{
    if (!quiet) {
        log_frame(time_ms, f);
    }
    (void)can_rb_push(bus, f);
}

static void usage(const char *prog)
{
    fprintf(stderr, "usage: %s [-n ticks] [-f] [-q]\n"
                    "  -n ticks  number of 10 ms ticks to run (default 100)\n"
                    "  -f        run the fault-injection script\n"
                    "  -q        do not print the frame log\n", prog);
}

int main(int argc, char **argv)
{
    uint32_t ticks = 100u;
    bool faults = false;
    bool quiet = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            long n = strtol(argv[++i], NULL, 10);
            if (n <= 0 || n > 1000000L) {
                usage(argv[0]);
                return 2;
            }
            ticks = (uint32_t)n;
        } else if (strcmp(argv[i], "-f") == 0) {
            faults = true;
        } else if (strcmp(argv[i], "-q") == 0) {
            quiet = true;
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    static can_ring_buffer_t bus;   /* static: no large objects on the stack */
    static dashboard_t dash;
    can_rb_init(&bus);
    dashboard_init(&dash, RX_TIMEOUT_MS, E2E_MAX_DELTA);

    uint8_t counter_offset = 0u;

    for (uint32_t tick = 0u; tick < ticks; tick++) {
        uint32_t now_ms = tick * ENGINE_MSG_PERIOD_MS;
        fault_t fault = faults ? fault_for_tick(tick) : FAULT_NONE;

        /* ---- engine ECU: transmit ---- */
        if (fault == FAULT_COUNTER_JUMP) {
            counter_offset = (uint8_t)(counter_offset + 5u);
        }
        engine_data_t eng = engine_model(tick);
        can_frame_t frame;
        engine_msg_encode(&frame, &eng, (uint8_t)(tick + counter_offset));

        switch (fault) {
        case FAULT_CORRUPT:
            frame.data[3] ^= 0x10u;  /* single bit error on the wire */
            bus_send(&bus, now_ms, &frame, quiet);
            break;
        case FAULT_REPEAT:
            bus_send(&bus, now_ms, &frame, quiet);
            bus_send(&bus, now_ms, &frame, quiet);
            break;
        case FAULT_DROP:
        case FAULT_SILENT:
            break;                   /* nothing reaches the dashboard */
        default:
            bus_send(&bus, now_ms, &frame, quiet);
            break;
        }

        /* ---- dashboard ECU: receive task ---- */
        can_frame_t rx;
        while (can_rb_pop(&bus, &rx)) {
            e2e_status_t status = E2E_OK;
            (void)dashboard_on_frame(&dash, &rx, &status);
            if (status != E2E_OK) {
                fprintf(stderr, "[%5u ms] E2E %s (counter %u)\n",
                        (unsigned)now_ms, e2e_status_name(status),
                        (unsigned)(rx.data[E2E_COUNTER_BYTE] &
                                   E2E_COUNTER_MASK));
            }
        }

        if (dashboard_tick(&dash, ENGINE_MSG_PERIOD_MS)) {
            fprintf(stderr, "[%5u ms] TIMEOUT: no valid EngineData for %u ms,"
                            " fail-safe values active\n",
                    (unsigned)now_ms, (unsigned)RX_TIMEOUT_MS);
        }
    }

    fprintf(stderr, "\nSummary after %u ticks (%u ms):\n", (unsigned)ticks,
            (unsigned)(ticks * ENGINE_MSG_PERIOD_MS));
    for (uint32_t s = 0u; s < DASH_STATUS_COUNT; s++) {
        fprintf(stderr, "  %-15s %u\n", e2e_status_name((e2e_status_t)s),
                (unsigned)dash.status_count[s]);
    }
    fprintf(stderr, "  %-15s %u\n", "TIMEOUTS", (unsigned)dash.timeouts);
    fprintf(stderr, "  %-15s %u\n", "RX_OVERFLOWS", (unsigned)bus.overflows);
    fprintf(stderr, "Last values: %.2f rpm, %.0f degC, %.1f %% throttle,"
                    " %.1f Nm\n", dash.data.rpm, dash.data.coolant_c,
            dash.data.throttle_pct, dash.data.torque_nm);
    return 0;
}
