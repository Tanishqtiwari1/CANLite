/*
 * can_frame.h - Classic CAN 2.0 data frame.
 *
 * A classic CAN frame carries an 11-bit (standard) identifier and up to
 * 8 data bytes. DLC = Data Length Code = number of valid bytes in data[].
 */
#ifndef CAN_FRAME_H
#define CAN_FRAME_H

#include <stdint.h>

#define CAN_MAX_DLC      8u
#define CAN_STD_ID_MASK  0x7FFu   /* 11-bit standard identifier */

typedef struct {
    uint32_t id;                  /* only the low 11 bits are used */
    uint8_t  dlc;                 /* 0..8 */
    uint8_t  data[CAN_MAX_DLC];
} can_frame_t;

#endif /* CAN_FRAME_H */
