/*
 * e2e.h - End-to-end protection for a CAN message, modelled on the idea of
 * AUTOSAR E2E Profile 1 (simplified, not a certified implementation).
 *
 * The sender adds two things to every frame:
 *   - byte 0:            CRC-8 (SAE J1850) over the Data ID and bytes 1..7
 *   - byte 1, bits 0..3: a 4-bit alive counter, +1 per frame, wraps 15 -> 0
 *
 * The receiver recomputes the CRC to catch corrupted data, and compares the
 * counter with the last one to catch repeated, lost or out-of-order frames.
 * The Data ID is the CAN identifier, so a frame sent with the wrong ID also
 * fails the CRC even though the ID itself is not in the payload.
 */
#ifndef E2E_H
#define E2E_H

#include <stdint.h>

#include "can_frame.h"

#define E2E_CRC_BYTE      0u
#define E2E_COUNTER_BYTE  1u
#define E2E_COUNTER_MASK  0x0Fu
#define E2E_COUNTER_MOD   16u

typedef enum {
    E2E_OK = 0,           /* counter advanced by exactly 1 */
    E2E_OK_SOME_LOST,     /* counter jumped, but by no more than max_delta */
    E2E_WRONG_CRC,        /* payload or ID corrupted */
    E2E_REPEATED,         /* same counter as the last frame */
    E2E_WRONG_SEQUENCE,   /* counter jumped by more than max_delta */
    E2E_INITIAL           /* first valid frame, nothing to compare with */
} e2e_status_t;

typedef struct {
    uint8_t last_counter;
    uint8_t max_delta;    /* largest accepted counter jump */
    uint8_t has_last;     /* 0 until the first valid frame arrives */
} e2e_receiver_t;

/* CRC-8 SAE J1850: poly 0x1D, init 0xFF, final XOR 0xFF.
 * Check value: crc8_sae_j1850("123456789") == 0x4B. */
uint8_t crc8_sae_j1850(const uint8_t *data, uint32_t len);

/* CRC of a frame: low byte of ID, high byte of ID, then data[1..dlc-1]. */
uint8_t e2e_frame_crc(const can_frame_t *frame);

/* Sender side: write the counter, then the CRC, into the frame. */
void e2e_protect(can_frame_t *frame, uint8_t counter);

/* Receiver side. */
void         e2e_receiver_init(e2e_receiver_t *rx, uint8_t max_delta);
e2e_status_t e2e_check(e2e_receiver_t *rx, const can_frame_t *frame);
const char  *e2e_status_name(e2e_status_t status);

#endif /* E2E_H */
