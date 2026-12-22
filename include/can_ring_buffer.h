/*
 * can_ring_buffer.h - Fixed-size FIFO of CAN frames.
 *
 * Models the receive queue between a CAN controller's interrupt (producer)
 * and the application task (consumer). No dynamic memory: the storage is a
 * static array inside the struct. The capacity is a power of two so that
 * the index wrap-around is a bitwise AND instead of a division.
 *
 * head and tail are free-running counters; they are masked only when used
 * as array indexes. head - tail is therefore the fill level, even after the
 * counters themselves overflow (unsigned arithmetic wraps modulo 2^32).
 */
#ifndef CAN_RING_BUFFER_H
#define CAN_RING_BUFFER_H

#include <stdbool.h>
#include <stdint.h>

#include "can_frame.h"

#define CAN_RB_CAPACITY 16u  /* must be a power of two */
#define CAN_RB_MASK     (CAN_RB_CAPACITY - 1u)

#if (CAN_RB_CAPACITY & CAN_RB_MASK) != 0
#error "CAN_RB_CAPACITY must be a power of two"
#endif

typedef struct {
    can_frame_t       frames[CAN_RB_CAPACITY];
    volatile uint32_t head;      /* next slot to write (producer) */
    volatile uint32_t tail;      /* next slot to read (consumer) */
    uint32_t          overflows; /* frames dropped because the queue was full */
} can_ring_buffer_t;

void     can_rb_init(can_ring_buffer_t *rb);
bool     can_rb_push(can_ring_buffer_t *rb, const can_frame_t *frame);
bool     can_rb_pop(can_ring_buffer_t *rb, can_frame_t *out);
uint32_t can_rb_count(const can_ring_buffer_t *rb);
bool     can_rb_is_empty(const can_ring_buffer_t *rb);
bool     can_rb_is_full(const can_ring_buffer_t *rb);

#endif /* CAN_RING_BUFFER_H */
