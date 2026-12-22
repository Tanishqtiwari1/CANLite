/*
 * dashboard.c - Receiver with E2E checking and timeout supervision.
 */
#include "dashboard.h"

#include <stddef.h>
#include <string.h>

static const engine_data_t FAIL_SAFE = {
    .rpm = 0.0, .coolant_c = -40.0, .throttle_pct = 0.0, .torque_nm = 0.0
};

void dashboard_init(dashboard_t *dash, uint32_t timeout_ms, uint8_t max_delta)
{
    memset(dash, 0, sizeof(*dash));
    e2e_receiver_init(&dash->e2e, max_delta);
    dash->data = FAIL_SAFE;
    dash->timeout_ms = timeout_ms;
}

bool dashboard_on_frame(dashboard_t *dash, const can_frame_t *frame,
                        e2e_status_t *status)
{
    if ((frame->id & CAN_STD_ID_MASK) != ENGINE_MSG_ID) {
        dash->ignored_ids++;   /* acceptance filter */
        return false;
    }

    e2e_status_t result = e2e_check(&dash->e2e, frame);
    if ((uint32_t)result < DASH_STATUS_COUNT) {
        dash->status_count[result]++;
    }
    if (status != NULL) {
        *status = result;
    }

    if (result != E2E_OK && result != E2E_OK_SOME_LOST &&
        result != E2E_INITIAL) {
        return false;          /* keep the last good values */
    }
    engine_msg_decode(frame, &dash->data);
    dash->ms_since_valid = 0u;
    dash->timed_out = false;
    return true;
}

bool dashboard_tick(dashboard_t *dash, uint32_t elapsed_ms)
{
    dash->ms_since_valid += elapsed_ms;

    if (!dash->timed_out && dash->ms_since_valid >= dash->timeout_ms) {
        dash->timed_out = true;
        dash->timeouts++;
        dash->data = FAIL_SAFE;
        return true;
    }
    return false;
}
