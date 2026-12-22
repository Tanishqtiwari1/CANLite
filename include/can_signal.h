/*
 * can_signal.h - Pack and unpack signals inside a CAN payload.
 *
 * A "signal" is a value (engine RPM, coolant temperature, ...) stored in a
 * run of bits inside the 8-byte payload, described the same way a DBC file
 * describes it:
 *
 *   start_bit  - bit position, numbered byte * 8 + bit (bit 0 = LSB of byte 0)
 *                Intel:    position of the signal's least significant bit
 *                Motorola: position of the signal's most significant bit
 *   length     - number of bits, 1..64
 *   byte order - Intel (little endian) or Motorola (big endian)
 *   is_signed  - raw value is two's complement
 *   factor, offset - physical = raw * factor + offset
 *   min, max   - physical range; values outside it are clamped when encoding
 */
#ifndef CAN_SIGNAL_H
#define CAN_SIGNAL_H

#include <stdbool.h>
#include <stdint.h>

#include "can_frame.h"

typedef enum {
    CAN_BYTE_ORDER_INTEL = 0,     /* little endian */
    CAN_BYTE_ORDER_MOTOROLA = 1   /* big endian */
} can_byte_order_t;

typedef struct {
    const char      *name;
    uint8_t          start_bit;
    uint8_t          length;
    can_byte_order_t byte_order;
    bool             is_signed;
    double           factor;
    double           offset;
    double           min;
    double           max;
} can_signal_t;

/* True if every bit of the signal lies inside a payload of `dlc` bytes. */
bool can_signal_fits(const can_signal_t *sig, uint8_t dlc);

/* Write the low `length` bits of `raw` into data[]. Other bits are kept. */
void can_signal_pack_raw(uint8_t data[CAN_MAX_DLC], const can_signal_t *sig,
                         uint64_t raw);

/* Read the signal's bits from data[] (no sign extension). */
uint64_t can_signal_unpack_raw(const uint8_t data[CAN_MAX_DLC],
                               const can_signal_t *sig);

/* Sign-extend a `length`-bit two's complement value to 64 bits. */
int64_t can_signal_sign_extend(uint64_t raw, uint8_t length);

/* Physical value -> clamped, scaled raw value, packed into data[]. */
void can_signal_encode(uint8_t data[CAN_MAX_DLC], const can_signal_t *sig,
                       double physical);

/* Unpacked raw value -> physical value. */
double can_signal_decode(const uint8_t data[CAN_MAX_DLC],
                         const can_signal_t *sig);

#endif /* CAN_SIGNAL_H */
