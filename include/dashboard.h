/*
 * dashboard.h - The receiving ECU (an instrument cluster).
 *
 * It accepts only EngineData frames, checks each one with E2E, and uses the
 * data only if the check passes. If no valid frame arrives for timeout_ms
 * it declares a timeout and switches to fail-safe values, so a dead sender
 * can never leave a stale RPM or throttle reading on the display.
 */
#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "can_frame.h"
#include "e2e.h"
#include "engine_msg.h"

#define DASH_STATUS_COUNT 6u  /* number of e2e_status_t values */

typedef struct {
    e2e_receiver_t e2e;
    engine_data_t  data;          /* last accepted (or fail-safe) values */
    uint32_t       ms_since_valid;
    uint32_t       timeout_ms;
    bool           timed_out;
    uint32_t       timeouts;      /* how many times a timeout started */
    uint32_t       ignored_ids;   /* frames for other IDs */
    uint32_t       status_count[DASH_STATUS_COUNT];
} dashboard_t;

void dashboard_init(dashboard_t *dash, uint32_t timeout_ms, uint8_t max_delta);

/* Handle one received frame. Returns true if its data was accepted.
 * *status (may be NULL) gets the E2E result; it is left unchanged for a
 * frame with another ID, which the acceptance filter drops unchecked. */
bool dashboard_on_frame(dashboard_t *dash, const can_frame_t *frame,
                        e2e_status_t *status);

/* Advance time. Returns true on the tick a timeout starts. */
bool dashboard_tick(dashboard_t *dash, uint32_t elapsed_ms);

#endif /* DASHBOARD_H */
