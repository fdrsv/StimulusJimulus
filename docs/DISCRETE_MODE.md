# Discrete stimulation: current vNext firmware

Reconciled **2026-12-04** against [the canonical sketch](../ino/StimulusJimulus/StimulusJimulus.ino). Source SHA-256 remains `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114`, the same bytes promoted in `a74b527`. This publication documents that implementation; it does not repair the open defects in [SOURCE_AUDIT.md](SOURCE_AUDIT.md).

## Target and operating model

Select `ino/StimulusJimulus/` alone in Arduino and target the original Teensy 3.5 with the explicit bundled `stimjim/` library. [BUILD_AND_TEST.md](BUILD_AND_TEST.md) records the options. This program and the [FOLLOW bench program](FOLLOW_BENCH.md) are alternative sketches requiring a different upload, not runtime modes of one binary.

The regular firmware holds 100 definitions in slots 0-99. `DEF` creates a waveform or a train, `ARM` selects/prepares one global program, and `RUN` executes it. Channel selection can be 0, 1, or both; both channels then share one protocol. Independent concurrent protocols are not implemented.

| Definition | Parameters | Source behavior |
| --- | --- | --- |
| `SQUARE` | `ch`, `mode`, `amp`, `width` | One constant phase, then grounding |
| `BIPHASIC_SQUARE` | `ch`, `mode`, `amp1`, `dur1`, `gap`, `amp2`, `dur2` | Two explicitly specified phases with grounding during the gap and after completion |
| `GAUSS` | `ch`, `mode`, `amp`, `vo`, `dur`, `dt`, `sigma` | Precomputed samples of `amp * exp(-((t-dur/2)^2)/(2*sigma^2)) + vo` |
| `TRAIN` | `base`, `period`, `count` or `dur` | Repeats a waveform slot; count takes precedence when both termination fields exist |

Waveform `mode=V` or `mode=I` is required. Voltage values use V/mV, current values use mA/uA, and times use s/ms/us with no separating space. Train period also accepts Hz. Accepted suffixes do not imply complete numeric or DAC-range validation: malformed/overflow/nonfinite inputs remain an open defect. Legacy `DEF WAVE`, `DEF TRAIN`, and `type=BIPHASIC` aliases remain implemented; their continued support is not a newly settled compatibility requirement.

## Commands and ownership

| Command | Current behavior and limits |
| --- | --- |
| `HELP`, `LIST`, `SHOW <slot>` | Print syntax, filled slots, or one definition |
| `DEF slot=... type=...` | Define a slot; an occupied slot can require Y/N confirmation |
| `ARM <slot>` | Select one program and prepare Gaussian tables when applicable |
| `RUN` | Execute the armed program and print its definition |
| `STOP` | When dispatched, stop timers, ground both outputs, clear DOUT/LEDs; retain the armed slot and trigger maps |
| `DOUT enabled=... width=...` | Configure a 3.3 V onset marker on Teensy pin 15 (historically GPIO10) |
| `TRIG in=<0|1> edge=<RISE|FALL> action=<ARM|RUN> slot=<n>` | Route IN0/IN1 digital edges; callbacks still prepare/print and silently ignore busy edges |
| `TRIGOFF in=<0|1>` | Disable that input's trigger mapping |
| `SAVE`, `LOAD` | EEPROM v4 persistence exists, but the complete image exceeds capacity; do not rely on it |
| `ERASE slot=<n>`, `ERASE ALL`, `Y`, `N` | Confirmation-based deletion; pending confirmation currently blocks STOP dispatch |

This sketch has no `FOLLOW`, strict prepared `FIRE`, bench `STATUS`, `HOLD`, or `TIMING` commands. A trigger RUN is not a pre-armed bounded FIRE operation. Live changes to armed/base/active definitions are not protected by immutable snapshots.

## Example syntax for a chosen dummy-load check

These values illustrate the parser, not electrode settings. Use empty slots and resolve any Y/N prompt before running. Startup itself performs a voltage sweep; disconnect electrodes before upload/reset. See the [regular bench checklist](BUILD_AND_TEST.md#bench-acceptance-work-not-yet-performed).

```text
HELP
TRIGOFF in=0
TRIGOFF in=1
DOUT enabled=1 width=500us
DEF slot=5 type=BIPHASIC_SQUARE ch=0 mode=I amp1=100uA dur1=200us gap=50us amp2=-100uA dur2=200us
DEF slot=6 type=TRAIN base=5 period=10ms count=3
SHOW 6
ARM 6
RUN
STOP
```

Other definition examples, to be used separately:

```text
DEF slot=0 type=SQUARE ch=0 mode=V amp=100mV width=200us
DEF slot=1 type=GAUSS ch=0 mode=V amp=100mV vo=0V dur=1ms dt=100us sigma=200us
```

## Timing, markers, stop, and faults

- Square and biphasic phase 1 are written directly during launch. DOUT rises before mode/DAC work. Phase timers start after the analog write, so requested durations do not describe all setup/transition overhead.
- Gaussian ARM prepares at most 4096 samples per channel in two shared int16 tables (16 KiB). Launch writes no sample immediately: sample 0 is written at one `dt`, then an additional callback grounds after the last sample. With `dur=1ms`, `dt=100us`, ideal cleanup is 1.2 ms after setup, not 1 ms.
- A counted train launches its first waveform directly. Later onsets are scheduled by a timer started after first-wave setup. The final counted launch ends train scheduling while its waveform completes; count=1 uses no train timer. Busy opportunities are skipped silently and can extend the train.
- Duration trains have different semantics: `dur <= period` permits one waveform to finish, while longer duration expiry is checked at period ticks. Expiry can ground an active biphasic waveform without cancelling its phase callback; that callback can subsequently restore output. This is a source-identified issue, not a measured event.
- A zero requested biphasic gap still includes grounding/mode/SPI overhead. Phase signs and charge balance are not enforced. DOUT is one marker per standalone waveform or whole train, not one marker per train pulse.
- DOUT's former 200 ms minimum clamp is removed, but its default remains 200 ms. Slot force-on overrides global off. Global width zero leaves the prior width; slot width zero inherits. Short-marker hardware limits remain unmeasured.
- Busy is global across waveform/train state. DOUT may remain active beyond analog busy. Dispatched STOP does not disable future mapped triggers; pending Y/N confirmation prevents dispatch entirely.
- Timer start results are ignored. There is no general latched-fault state or independent hard timeout equivalent to the bench sketch. Current HELP's immediate-STOP wording must be read with the pending-confirmation defect.

## Persistence and startup

The complete EEPROM v4 image is **4129 bytes**, versus **4096 bytes** available: header 24, slots 3600, global marker settings 5, slot mode overrides 100, slot widths 400. CRC and a version bump do not resolve this 33-byte overflow. v3 images are rejected without migration; header `bytes` does not guard total capacity. SAVE/LOAD and active LOAD need repair before persistence acceptance.

The bundled driver's `begin()` calibrates ADC/current monitoring while grounded. The regular sketch repeats these routines and calls `getVoltageOffsets()`, enabling both voltage outputs and sweeping DAC codes -100 through 99 before final grounding/disarm. Boot/reset are therefore not electrically quiet by source inspection.

## Evidence and next work

Real target compilation and target ABI/EEPROM layout checks are recorded in [BUILD_AND_TEST.md](BUILD_AND_TEST.md). No host runtime test suite exercises the regular engine; FOLLOW host tests apply only to the separate bench engine. No current discrete waveform/charge/latency acceptance captures were supplied. Historical TTL observations are recorded separately in [BENCH_RESULTS.md](BENCH_RESULTS.md).

[REMAINING_ISSUES.md](REMAINING_ISSUES.md) indexes A1-A9 and the outstanding design decisions. Start a bounded reliability task from those findings; do not infer their resolution from the newer waveform syntax or from the bench sketch's independent protections.
