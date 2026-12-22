/*
 * engine_msg.h - The one message on our simulated bus: EngineData, 0x100.
 *
 * Layout of the 8-byte payload (bit numbers are byte * 8 + bit):
 *
 *   Signal        Start  Len  Order     Signed  Factor  Offset  Range
 *   CRC8              0    8  Intel     no      1       0       E2E
 *   AliveCounter      8    4  Intel     no      1       0       0..15
 *   EngineSpeed      16   16  Intel     no      0.25    0       0..16383.75 rpm
 *   CoolantTemp      32    8  Intel     no      1       -40     -40..215 degC
 *   Throttle         40    8  Intel     no      0.4     0       0..100 %
 *   EngineTorque     55   12  Motorola  yes     0.5     0       -1024..1023.5 Nm
 *
 * EngineTorque is big endian and crosses bytes 6 and 7 on purpose, to show
 * the Motorola bit order. Sent every 10 ms.
 */
#ifndef ENGINE_MSG_H
#define ENGINE_MSG_H

#include <stdint.h>

#include "can_frame.h"
#include "can_signal.h"

#define ENGINE_MSG_ID        0x100u
#define ENGINE_MSG_DLC       8u
#define ENGINE_MSG_PERIOD_MS 10u

typedef struct {
    double rpm;
    double coolant_c;
    double throttle_pct;
    double torque_nm;
} engine_data_t;

extern const can_signal_t SIG_ENGINE_SPEED;
extern const can_signal_t SIG_COOLANT_TEMP;
extern const can_signal_t SIG_THROTTLE;
extern const can_signal_t SIG_ENGINE_TORQUE;

/* Build a complete, E2E-protected EngineData frame. */
void engine_msg_encode(can_frame_t *frame, const engine_data_t *in,
                       uint8_t counter);

/* Read the signals back out (does not check E2E). */
void engine_msg_decode(const can_frame_t *frame, engine_data_t *out);

#endif /* ENGINE_MSG_H */
