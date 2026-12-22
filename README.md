# CANLite

A small automotive CAN communication stack in Embedded C (C99), tested on a
PC, with no hardware needed.

An **engine ECU** sends an `EngineData` message every 10 ms. A **dashboard ECU**
receives it through an interrupt-style ring buffer and decodes the signals. It
checks each frame with AUTOSAR-style end-to-end (E2E) protection, a CRC-8 plus
an alive counter, and switches to fail-safe values if the sender goes silent.
A fault-injection script breaks the bus on purpose, and a separate Python tool
checks the resulting CAN log.

```
 Engine ECU                      "CAN bus"                    Dashboard ECU
 engine_model()  ──encode──►  ring buffer (16)  ──pop──►  E2E check ──► decode
  + counter, CRC              (RX interrupt)              timeout supervision
                                     │
                                     └── candump log ──► tools/check_log.py
```

## Build and run

Needs a C99 compiler (gcc or clang), `make` and Python 3.

```bash
make            # build (strict warnings, -Werror)
make test       # 15 unit tests, 137 checks
make sim        # run the simulator with the fault script
make check      # unit tests + simulator log verified by the Python tool
make sanitize   # everything again under AddressSanitizer + UBSan
```

Simulator options: `./build/canlite_sim [-n ticks] [-f] [-q]`. Frames go to
stdout in candump format (`(0.010000) vcan0 100#...`) and events to stderr.

## What is in it

| File | What it does |
|---|---|
| `include/can_frame.h` | Classic CAN 2.0 frame: 11-bit ID, DLC, 8 data bytes |
| `src/can_signal.c` | DBC-style signal packing with **bitwise operations**: Intel (little endian) and Motorola (big endian) byte order, signed values with sign extension, factor/offset scaling, range clamping |
| `src/can_ring_buffer.c` | Fixed-size FIFO between the RX interrupt and the application task. Power-of-two size so wrap-around is `index & mask`; free-running counters; no `malloc` |
| `src/e2e.c` | CRC-8 SAE J1850 (poly 0x1D) and a 4-bit alive counter, modelled on AUTOSAR E2E Profile 1. Detects corrupted, repeated, lost and out-of-order frames |
| `src/engine_msg.c` | The `EngineData` (0x100) message definition: speed, coolant temperature, throttle, torque |
| `src/dashboard.c` | Receiver: acceptance filter, E2E check, 30 ms timeout, fail-safe values |
| `src/main.c` | 10 ms scheduler loop, fault injection, candump logging |
| `tests/test_main.c` | Unit tests, including all 64 single-bit errors and ring-buffer counter overflow |
| `tools/check_log.py` | Second implementation in Python: re-verifies CRCs, counters, timeouts and signal ranges from the log |

### Message layout: EngineData, ID 0x100, DLC 8, every 10 ms

| Signal | Start bit | Length | Order | Signed | Factor | Offset | Range |
|---|---|---|---|---|---|---|---|
| CRC8 | 0 | 8 | Intel | no | 1 | 0 | E2E |
| AliveCounter | 8 | 4 | Intel | no | 1 | 0 | 0..15 |
| EngineSpeed | 16 | 16 | Intel | no | 0.25 | 0 | 0..16383.75 rpm |
| CoolantTemp | 32 | 8 | Intel | no | 1 | −40 | −40..215 °C |
| Throttle | 40 | 8 | Intel | no | 0.4 | 0 | 0..100 % |
| EngineTorque | 55 | 12 | Motorola | yes | 0.5 | 0 | −1024..1023.5 Nm |

### Fault script (`-f`) and the expected result

| Tick | Fault | Receiver sees |
|---|---|---|
| 20 | one bit flipped after the CRC was added | `WRONG_CRC`, data ignored |
| 35 | frame lost | `OK_SOME_LOST` on the next frame |
| 50 | frame sent twice | `REPEATED` |
| 60 | sender's counter jumps by 5 | `WRONG_SEQUENCE` |
| 70–74 | sender silent for 50 ms | `TIMEOUT` → fail-safe values, then recovery |

`make check` asserts these exact counts: 88 OK, 1 INITIAL, 1 WRONG_CRC, 2
OK_SOME_LOST, 1 REPEATED, 2 WRONG_SEQUENCE, 1 TIMEOUT.

## Design choices

- **No dynamic memory.** All storage is static or on the stack, as on most
  microcontrollers and in MISRA-style code.
- **Fixed-width types** (`uint8_t`, `uint32_t`) everywhere; builds with
  `-Wconversion -Wsign-conversion -Werror`.
- **Bit-by-bit signal walk** instead of byte shifting: slower, but one short
  loop handles both byte orders and signals that cross byte boundaries.
- **Counter arithmetic modulo 16**: `(new - old) & 0x0F`, so 15 → 0 is a step
  of 1, not −15.
- **A bad CRC never updates the counter**, because nothing in a corrupted
  frame can be trusted.
- **The `volatile` ring-buffer indexes** stop the compiler from caching them
  in a register across the interrupt boundary. On a multi-core chip you would
  also need memory barriers or atomics.

## Limitations

This is a learning project, not production code: one message only, no real
CAN controller driver, no bit stuffing or arbitration (the controller hardware
does those), and only a simplified version of the AUTOSAR E2E state machine.
A natural next step is to port `src/` to an STM32 or ESP32 and talk to a
real CAN transceiver, or to replay the log on Linux with `vcan` and `can-utils`.
