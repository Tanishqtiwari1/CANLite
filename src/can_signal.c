/*
 * can_signal.c - Bit-level packing of DBC-style signals.
 *
 * Both byte orders are handled by walking the signal one bit at a time and
 * computing the payload position of each bit:
 *
 *   Intel:    LSB sits at start_bit; each next bit is start_bit + i.
 *   Motorola: MSB sits at start_bit; moving towards the LSB goes down inside
 *             a byte (bit 7 -> bit 0) and then jumps to bit 7 of the NEXT
 *             byte, i.e. position + 15.
 *
 * This is slower than shifting whole bytes, but it is short, easy to check
 * against a DBC and has no special cases for signals that cross bytes.
 */
#include "can_signal.h"

#include <math.h>
#include <stddef.h>

/* Payload position of the bit that is `steps` bits after the start bit,
 * in the walking order described above. Returns -1 if it leaves the frame. */
static int bit_position(const can_signal_t *sig, uint8_t steps)
{
    int pos = (int)sig->start_bit;

    if (sig->byte_order == CAN_BYTE_ORDER_INTEL) {
        pos += (int)steps;
    } else {
        for (uint8_t i = 0u; i < steps; i++) {
            pos = ((pos % 8) == 0) ? (pos + 15) : (pos - 1);
        }
    }
    return (pos < (int)(CAN_MAX_DLC * 8u)) ? pos : -1;
}

/* Signal bit number (0 = LSB) for the `steps`-th bit visited. Intel walks
 * from the LSB up, Motorola walks from the MSB down. */
static uint8_t value_bit(const can_signal_t *sig, uint8_t steps)
{
    return (sig->byte_order == CAN_BYTE_ORDER_INTEL)
               ? steps
               : (uint8_t)(sig->length - 1u - steps);
}

bool can_signal_fits(const can_signal_t *sig, uint8_t dlc)
{
    if (sig == NULL || sig->length == 0u || sig->length > 64u ||
        dlc > CAN_MAX_DLC) {
        return false;
    }
    for (uint8_t i = 0u; i < sig->length; i++) {
        int pos = bit_position(sig, i);
        if (pos < 0 || pos >= (int)(dlc * 8u)) {
            return false;
        }
    }
    return true;
}

void can_signal_pack_raw(uint8_t data[CAN_MAX_DLC], const can_signal_t *sig,
                         uint64_t raw)
{
    for (uint8_t i = 0u; i < sig->length; i++) {
        int pos = bit_position(sig, i);
        if (pos < 0) {
            return; /* caller should have checked can_signal_fits() */
        }
        unsigned upos = (unsigned)pos;          /* known >= 0 here */
        unsigned byte_idx = upos / 8u;
        uint8_t mask = (uint8_t)(1u << (upos % 8u));

        if ((raw >> value_bit(sig, i)) & 1u) {
            data[byte_idx] |= mask;            /* set bit */
        } else {
            data[byte_idx] &= (uint8_t)~mask;  /* clear bit */
        }
    }
}

uint64_t can_signal_unpack_raw(const uint8_t data[CAN_MAX_DLC],
                               const can_signal_t *sig)
{
    uint64_t raw = 0u;

    for (uint8_t i = 0u; i < sig->length; i++) {
        int pos = bit_position(sig, i);
        if (pos < 0) {
            break;
        }
        unsigned upos = (unsigned)pos;          /* known >= 0 here */
        if (((unsigned)data[upos / 8u] >> (upos % 8u)) & 1u) {
            raw |= (uint64_t)1u << value_bit(sig, i);
        }
    }
    return raw;
}

int64_t can_signal_sign_extend(uint64_t raw, uint8_t length)
{
    if (length == 0u || length >= 64u) {
        return (int64_t)raw;
    }
    uint64_t sign_bit = (uint64_t)1u << (length - 1u);
    uint64_t value_mask = ((uint64_t)1u << length) - 1u;

    raw &= value_mask;
    if (raw & sign_bit) {
        raw |= ~value_mask;  /* fill the upper bits with 1s */
    }
    return (int64_t)raw;
}

void can_signal_encode(uint8_t data[CAN_MAX_DLC], const can_signal_t *sig,
                       double physical)
{
    if (physical < sig->min) {
        physical = sig->min;
    }
    if (physical > sig->max) {
        physical = sig->max;
    }
    int64_t raw = (int64_t)llround((physical - sig->offset) / sig->factor);

    /* Casting to uint64_t keeps the two's complement bit pattern; packing
     * then keeps only the low `length` bits. */
    can_signal_pack_raw(data, sig, (uint64_t)raw);
}

double can_signal_decode(const uint8_t data[CAN_MAX_DLC],
                         const can_signal_t *sig)
{
    uint64_t raw = can_signal_unpack_raw(data, sig);
    double value = sig->is_signed
                       ? (double)can_signal_sign_extend(raw, sig->length)
                       : (double)raw;
    return value * sig->factor + sig->offset;
}
