/*
 * e2e.c - CRC-8 and alive-counter checks for CAN frames.
 */
#include "e2e.h"

#include <stddef.h>

uint8_t crc8_sae_j1850(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0xFFu;

    for (uint32_t i = 0u; i < len; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; bit++) {
            /* MSB first: if the top bit is 1, shift and XOR the polynomial */
            uint8_t shifted = (uint8_t)((unsigned)crc << 1);
            crc = (crc & 0x80u) ? (uint8_t)(shifted ^ 0x1Du) : shifted;
        }
    }
    return (uint8_t)(crc ^ 0xFFu);
}

uint8_t e2e_frame_crc(const can_frame_t *frame)
{
    uint8_t buf[2u + CAN_MAX_DLC];
    uint32_t n = 0u;

    buf[n++] = (uint8_t)(frame->id & 0xFFu);         /* Data ID, low byte */
    buf[n++] = (uint8_t)((frame->id >> 8) & 0xFFu);  /* Data ID, high byte */
    for (uint8_t i = E2E_COUNTER_BYTE; i < frame->dlc; i++) {
        buf[n++] = frame->data[i];                    /* skip the CRC byte */
    }
    return crc8_sae_j1850(buf, n);
}

void e2e_protect(can_frame_t *frame, uint8_t counter)
{
    uint8_t *cnt = &frame->data[E2E_COUNTER_BYTE];

    *cnt = (uint8_t)((*cnt & (uint8_t)~E2E_COUNTER_MASK) |
                     (counter & E2E_COUNTER_MASK));
    frame->data[E2E_CRC_BYTE] = e2e_frame_crc(frame);
}

void e2e_receiver_init(e2e_receiver_t *rx, uint8_t max_delta)
{
    rx->last_counter = 0u;
    rx->max_delta = max_delta;
    rx->has_last = 0u;
}

e2e_status_t e2e_check(e2e_receiver_t *rx, const can_frame_t *frame)
{
    if (frame->dlc < 2u ||
        frame->data[E2E_CRC_BYTE] != e2e_frame_crc(frame)) {
        return E2E_WRONG_CRC;  /* never trust the counter of a bad frame */
    }

    uint8_t counter = frame->data[E2E_COUNTER_BYTE] & E2E_COUNTER_MASK;

    if (!rx->has_last) {
        rx->has_last = 1u;
        rx->last_counter = counter;
        return E2E_INITIAL;
    }

    /* Distance forward, modulo 16: 15 -> 0 is a delta of 1, not -15. */
    uint8_t delta = (uint8_t)((counter - rx->last_counter) &
                              (E2E_COUNTER_MOD - 1u));

    if (delta == 0u) {
        return E2E_REPEATED;   /* keep last_counter as it was */
    }
    rx->last_counter = counter;
    if (delta == 1u) {
        return E2E_OK;
    }
    return (delta <= rx->max_delta) ? E2E_OK_SOME_LOST : E2E_WRONG_SEQUENCE;
}

const char *e2e_status_name(e2e_status_t status)
{
    switch (status) {
    case E2E_OK:             return "OK";
    case E2E_OK_SOME_LOST:   return "OK_SOME_LOST";
    case E2E_WRONG_CRC:      return "WRONG_CRC";
    case E2E_REPEATED:       return "REPEATED";
    case E2E_WRONG_SEQUENCE: return "WRONG_SEQUENCE";
    case E2E_INITIAL:        return "INITIAL";
    default:                 return "UNKNOWN";
    }
}
