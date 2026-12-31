# Level 2 – Timers and Non-Blocking Code

A rewrite of the Level 1 Parking Distance Alert so that nothing in `loop()` blocks and timing stays accurate. Built for Arduino Uno and simulated in Tinkercad Circuits.

**Tinkercad simulation:** https://www.tinkercad.com/things/hts6NKsNc8I-level-2-non-blocking-parking-distance-simple-circuit



## What it does
Three jobs run at different rates from one loop, with no `delay()` anywhere:

| Job | Rate | How |
|---|---|---|
| Ultrasonic distance reading | every 60 ms | Timer tick schedules the trigger, an interrupt measures the echo |
| Status LED blink (D13) | every 500 ms | Timer tick |
| Buzzer beeping | every 80–600 ms, faster when closer | Timer tick + `tone()` with a duration |

The buzzer rules are unchanged from Level 1: silent beyond 100 cm, faster beeps from 100 cm to 10 cm, continuous tone at 10 cm or closer. Once per second the Serial Monitor prints the distance, a status (`OUT OF RANGE`, `IN RANGE (far)`, `NEAR` or `TOO CLOSE`) and `max_loop_us`, the longest time one pass of `loop()` took. Example: `distance_cm=32.4  status=NEAR  max_loop_us=84`.

## Why the rewrite (the note)
The Level 1 code used `millis()` instead of `delay()`, but it still blocked in one place: `pulseIn()` waits for the echo and can hold the CPU for up to 30 ms on every reading. During that wait the buzzer timing and every other job are frozen, so a beep can be late and a second task could not run at its own rate.

Level 2 removes every wait:
- **Timer1 interrupt** gives a 1 ms tick counter. Tasks compare against that counter instead of polling `millis()`, and each task advances by its own period so its rate does not drift.
- **External interrupt on the ECHO pin (D2)** measures the echo pulse in the background. `loop()` only checks a flag.
- **A small state machine** (`IDLE → TRIG_HIGH → WAIT_ECHO`) sends the 10 µs trigger pulse using `micros()` instead of `delayMicroseconds()`, and applies the 30 ms timeout by comparing ticks.

## Wiring
| Part | Arduino Uno |
|---|---|
| HC-SR04 VCC | 5V |
| HC-SR04 GND | GND |
| HC-SR04 TRIG | D7 |
| HC-SR04 ECHO | **D2** (moved from D6, interrupts work only on D2/D3) |
| Buzzer + | D8 |
| Buzzer – | GND |
| LED anode (through 220 Ω) | D13 |
| LED cathode | GND |

## How to run
1. Open the Tinkercad link above, or build the circuit from the wiring table (Arduino Uno R3, ultrasonic distance sensor, piezo buzzer, LED with 220 Ω resistor).
2. Open the **Code** panel, switch to **Text**, and paste `level2_nonblocking.ino`.
3. Click **Start Simulation**, open the **Serial Monitor**, and move the object closer to and farther from the sensor.
4. The LED should keep blinking steadily while the buzzer rate changes with distance.

On real hardware, wire the same pins, upload `level2_nonblocking.ino` from Arduino IDE (board: Arduino Uno), and open Serial Monitor at 9600 baud.

## Results: loop time before and after
Both sketches print the longest `loop()` pass once per second. Both use the same circuit (ECHO on D2), so just swap the code. Run each, move the object around, and write down a typical value.

| Version | Sketch | Longest loop pass |
|---|---|---|
| Level 1 (blocking `pulseIn`) | `baseline/level1_baseline_timing.ino` | ___ µs |
| Level 2 (timer + interrupt) | `level2_nonblocking.ino` | ___ µs |

(Fill in the measured numbers from your own run. Simulator timing is approximate, so treat the comparison as indicative.)

## Decisions
- **Timer1 for the tick:** `millis()` uses Timer0 and `tone()` uses Timer2, so Timer1 is free. CTC mode with prescaler 64 and compare value 249 gives exactly 1 ms at 16 MHz.
- **Interrupt service routines stay tiny:** the timer ISR only increments a counter, and the echo ISR only stores timestamps and sets a flag. All real work happens in `loop()`.
- **`volatile` plus atomic copies:** every variable shared with an ISR is `volatile`, and multi-byte values are copied with interrupts briefly disabled, because 32-bit reads are not atomic on this 8-bit CPU.
- **ECHO moved to D2:** `attachInterrupt()` on the Uno works only on D2 and D3.
- **No `delayMicroseconds()` either:** the 10 µs trigger is timed with `micros()` in the state machine, so the loop contains no busy-wait at all.
- **`last += period` scheduling:** keeps each task's rate steady even if one pass is a little late.
- **Serial printing once per second:** printing is the slowest thing in the loop, so it is kept infrequent.

## Files
- `level2_nonblocking.ino` – the non-blocking version
- `baseline/level1_baseline_timing.ino` – Level 1 logic with loop timing, for comparison
- `tinkercad_circuit_level2.png` – screenshot of the Level 2 circuit (add yours)
