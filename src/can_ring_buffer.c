/*
 * can_ring_buffer.c - Single-producer / single-consumer frame queue.
 *
 * On a real microcontroller push() would run in the CAN RX interrupt and
 * pop() in the main loop. Each index is written by only one side, which is
 * what keeps this safe without a lock on a single core (a multi-core target
 * would also need memory barriers).
 */
#include "can_ring_buffer.h"

#include <string.h>

void can_rb_init(can_ring_buffer_t *rb)
{
    memset(rb, 0, sizeof(*rb));
}

uint32_t can_rb_count(const can_ring_buffer_t *rb)
{
    return rb->head - rb->tail;
}

bool can_rb_is_empty(const can_ring_buffer_t *rb)
{
    return can_rb_count(rb) == 0u;
}

bool can_rb_is_full(const can_ring_buffer_t *rb)
{
    return can_rb_count(rb) >= CAN_RB_CAPACITY;
}

bool can_rb_push(can_ring_buffer_t *rb, const can_frame_t *frame)
{
    if (can_rb_is_full(rb)) {
        rb->overflows++;  /* drop the newest frame, keep the queue intact */
        return false;
    }
    rb->frames[rb->head & CAN_RB_MASK] = *frame;
    rb->head++;           /* publish only after the frame is copied */
    return true;
}

bool can_rb_pop(can_ring_buffer_t *rb, can_frame_t *out)
{
    if (can_rb_is_empty(rb)) {
        return false;
    }
    *out = rb->frames[rb->tail & CAN_RB_MASK];
    rb->tail++;
    return true;
}
