# Opening task for a new chat

Reconciled **2026-12-04**. Clone/open the actual repository before using this task; a conversation transcript does not replace source files. The commit containing this file publishes both firmware targets and their documentation/tests. Read current Git HEAD for its identifier.

Paste this into the new chat:

```text
Continue StimulusJimulus in this repository for the original Teensy 3.5 StimJim hardware.

Read AGENTS.md, START_HERE.md, docs/HANDOFF.md, docs/REMAINING_ISSUES.md,
docs/BENCH_RESULTS.md and docs/BUILD_AND_TEST.md. Read docs/SOURCE_AUDIT.md for
regular-engine source findings and the guide for the selected firmware target.
Inspect branch/HEAD/status and preserve later work. Prefer actual source and dated
evidence over earlier assistant claims. Do not upload firmware as part of orientation.

There are TWO separate sketches, each built/opened alone:
- ino/StimulusJimulus/StimulusJimulus.ino: regular discrete vNext. Read
  docs/DISCRETE_MODE.md. It has square/Gaussian/biphasic waveforms, trains, V/I modes,
  CLI, digital triggers and DOUT. Its SHA-256 is
  a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114.
  Preserve its implemented vNext behavior; the reference attachment is older.
- ino/StimulusJimulusFollowBench/StimulusJimulusFollowBench.ino plus FollowBenchCore.h:
  read docs/FOLLOW_BENCH.md. Nominal 0-3.3 V IN0 pin22/A8 to OUT0 voltage, ADC0 at
  20 kHz, channel1 grounded, HOLD/STOP/STATUS, strict commands, fault latch, optional
  pin15 timing pulses, separate 30-second FOLLOW/HOLD timeout. Bench loads only.
  No squaring, smoothing, baseline subtraction, EEPROM, triggers or charge recovery.

Bundled stimjim/ metadata 0.17 is the explicit hardware dependency; preserve its API
names. Recorded toolchain: CLI1.3.1 / Teensy1.60.0 / ArmGNU11.3.1, USB Serial,
120MHz, Faster/-O2; FOLLOW uses ADC9.1. Both target builds passed on 2026-12-04:
discrete 68988 program/26580 globals, bench 49996/5460. FOLLOW host simulation
passed 24790 checks; it tests the real core/parser, not peripherals or the regular
engine. Exact logs/hashes are in docs/validation/2026-12-04/reconciliation.json.

Open regular A1-A9 issues include ISR preparation/printing; confirmation-blocked
STOP; 4129-byte EEPROM image versus 4096 capacity; Gaussian onset/occupancy;
live edits/LOAD; busy ticks and duration-train completion/reactivation; numeric,
DAC/timer/line validation; startup voltage sweep; and global output ownership.
Strict prepared FIRE and independent simultaneous protocols are not implemented.

The user reported bench upload, working HOLD and passing shutdown checks. Exact
flashed identity, numerical voltage/timing and raw captures remain unverified.
Scope: Keysight DSOX1204G, passive probes only; initial unloaded/earth-referenced
functional setup. NI: LabVIEW, reported 20kHz system clock, BNC-2110 physical AO1;
that is a connector block, not the DAQ model. Actual AO timing/mapping is unknown.
Triangle FOLLOW was requested/instructed but no FOLLOW results were supplied.
Next bench evidence is a verified NI triangle plus complete FOLLOW STATUS and
input/output captures, recording load, grounding, bandwidth and scope settings.
Use docs/BENCH_RESULTS.md; do not turn missing measurements into passes.

For later experiments the user wants sampled voltage reproduction of a squared
raw/downsampled microvolt recording; gain/units, preprocessing, electrode material/
area/return, duration, charge/polarization limits and recovery remain unresolved.
Do not silently add recovery, change a baseline or substitute pulse modulation.

Start by reporting the actual current state and the next bounded task. Continue
within my next request; do not automatically implement every open feature.
```

## Possible next requests

These are alternatives, not a batch instruction:

- Continue NI triangle commissioning and interpret STATUS plus scope PNG/CSV evidence.
- Repair confirmation-independent STOP with explicit abort/disarm/retrigger semantics.
- Design capacity-safe EEPROM serialization and an explicit v3/v4 compatibility policy.
- Correct Gaussian/train onset, occupancy and termination with timer-failure handling.
- Specify prepared triggering or independent-channel execution for the exact hardware and timing requirements.

Use [FIRMWARE_HISTORY.md](FIRMWARE_HISTORY.md) to inspect previous versions. Keep active source paths stable and use Git commits for revisions.
