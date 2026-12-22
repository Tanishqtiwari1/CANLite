/*
 * engine_msg.c - Encode and decode the EngineData message.
 */
#include "engine_msg.h"

#include <string.h>

#include "e2e.h"

/*                                  name           start len order                    signed factor offset min      max */
const can_signal_t SIG_ENGINE_SPEED  = {"EngineSpeed",  16, 16, CAN_BYTE_ORDER_INTEL,    false, 0.25, 0.0,   0.0,     16383.75};
const can_signal_t SIG_COOLANT_TEMP  = {"CoolantTemp",  32,  8, CAN_BYTE_ORDER_INTEL,    false, 1.0,  -40.0, -40.0,   215.0};
const can_signal_t SIG_THROTTLE      = {"Throttle",     40,  8, CAN_BYTE_ORDER_INTEL,    false, 0.4,  0.0,   0.0,     100.0};
const can_signal_t SIG_ENGINE_TORQUE = {"EngineTorque", 55, 12, CAN_BYTE_ORDER_MOTOROLA, true,  0.5,  0.0,   -1024.0, 1023.5};

void engine_msg_encode(can_frame_t *frame, const engine_data_t *in,
                       uint8_t counter)
{
    memset(frame, 0, sizeof(*frame));
    frame->id = ENGINE_MSG_ID;
    frame->dlc = ENGINE_MSG_DLC;

    can_signal_encode(frame->data, &SIG_ENGINE_SPEED, in->rpm);
    can_signal_encode(frame->data, &SIG_COOLANT_TEMP, in->coolant_c);
    can_signal_encode(frame->data, &SIG_THROTTLE, in->throttle_pct);
    can_signal_encode(frame->data, &SIG_ENGINE_TORQUE, in->torque_nm);

    e2e_protect(frame, counter);  /* counter + CRC go in last */
}

void engine_msg_decode(const can_frame_t *frame, engine_data_t *out)
{
    out->rpm = can_signal_decode(frame->data, &SIG_ENGINE_SPEED);
    out->coolant_c = can_signal_decode(frame->data, &SIG_COOLANT_TEMP);
    out->throttle_pct = can_signal_decode(frame->data, &SIG_THROTTLE);
    out->torque_nm = can_signal_decode(frame->data, &SIG_ENGINE_TORQUE);
}
