# StimulusJimulus project handoff

Current reconciliation: **2026-12-04**. This file supersedes earlier current-status summaries while preserving dated validation snapshots. The publication adds the existing FOLLOW bench implementation/tests and reconciled documentation; it does not change the reviewed regular firmware, hardware library, or immutable references.

## Repository, targets and identities

Repository: `https://github.com/fdrsv/StimulusJimulus.git`. Work on local `main` tracking `origin/main`. Fetch and push-access dry run succeeded; the starting local/remote head was `a74b527035291cb1b83cdd54df41b08d8ae289cb`. Use `git log -1` for the commit containing this handoff; do not confuse the software publication with the board's flashed identity.

| Item | Source / identity |
| --- | --- |
| Discrete vNext | [ino/StimulusJimulus/StimulusJimulus.ino](../ino/StimulusJimulus/StimulusJimulus.ino), SHA-256 `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114` |
| Continuous bench | [ino/StimulusJimulusFollowBench/StimulusJimulusFollowBench.ino](../ino/StimulusJimulusFollowBench/StimulusJimulusFollowBench.ino) and [FollowBenchCore.h](../ino/StimulusJimulusFollowBench/FollowBenchCore.h); exact hashes in the current reconciliation record |
| Hardware library | Explicit bundled `stimjim/`, metadata 0.17; unchanged source/API identifiers |
| Supplied baseline | Immutable `reference/attachments/stimJimParametricPulser(20261023-000645).ino`, SHA-256 `3d0188098caa859588102c8a7c6e644c27b3156e4178f0346279d83abb7b3064` |
| Toolchain | Arduino CLI 1.3.1 / Teensy 1.60.0 / Arm GNU 11.3.1; ADC 9.1 for FOLLOW; USB Serial / 120 MHz / Faster (-O2) |
| Device identity | Original Teensy 3.5 project target; physical board revision and exact flashed source/options/hash remain unverified |

The original 19-commit history remains an ancestor; `ef3dcf0` is a pure rename and `a74b527` promotes vNext. The pre-vNext renamed source matches the supplied attachment after newline normalization. Old local stock/step/version copies were removed after fingerprinting; a local ignored recovery snapshot is not part of a fresh clone. See [FIRMWARE_HISTORY.md](FIRMWARE_HISTORY.md).

Open/build one sketch directory at a time. Uploading either program replaces the other. Regular and bench command sets are separate; no combined runtime mode selector is implemented.

## Discrete stimulation: implemented and open

[DISCRETE_MODE.md](DISCRETE_MODE.md) documents the actual current CLI and execution behavior. The regular engine implements 100 slots, SQUARE/GAUSS/BIPHASIC_SQUARE, train wrappers, explicit V/I waveform mode, unit suffixes, ARM/RUN, digital triggers and DOUT markers. vNext adds trimmed DEF syntax, direct first train launch, improved counted completion, removal of the 200 ms marker minimum and correct slot force-on over global off. Legacy aliases remain.

The regular engine is still global: one protocol on channel 0/1/both, not independent experiments. Strict prepared FIRE is absent. Gaussian onset/cleanup and duration trains do not have the same timing semantics as square/count paths. STOP is blocked by pending Y/N confirmation, retains trigger maps after dispatch, and timer-start failures are ignored. Startup explicitly sweeps voltage on both outputs. EEPROM v4 needs **4129 bytes versus 4096 available**; CRC/version checks do not repair this.

[REMAINING_ISSUES.md](REMAINING_ISSUES.md) indexes A1-A9, with detailed symbols/timing in [SOURCE_AUDIT.md](SOURCE_AUDIT.md). Suggested early bounded tasks are STOP dispatch/abort policy and bounded EEPROM serialization; no full repair or migration policy is selected by this publication. Define train-duration semantics, trigger acceptance/latency, active edits and independent-channel ownership before implementing those larger changes.

## Continuous bench: implemented and user decisions

[FOLLOW_BENCH.md](FOLLOW_BENCH.md) is the current operating guide. ADC0 samples IN0 pin 22/A8 at a nominal 20 kHz using a nonblocking previous-conversion pipeline. Prepared mapping converts 12-bit readings to bounded positive DAC codes for nominal 0-3.3 V input/output on channel 0. Channel 1 stays grounded. HOLD writes a fixed voltage without sampling. Boot is grounded; startup does not invoke the regular sketch's voltage sweep. The driver still performs its grounded ADC/current calibration.

Commands: FOLLOW, `HOLD voltage=...V|mV`, STOP, STATUS, TIMING ON/OFF and HELP. FOLLOW/HOLD reject active restart and each has a separate 30-second cleanup timer. ADC/setup/timer/overrun failures latch FAULT until STOP. Last-fault history remains visible; STATUS flags and last DAC are commanded state, not measured analog readback. Optional callback pulses use pin 15; default off. No EEPROM, digital triggers, squaring, baseline subtraction, smoothing, recovery or source-validity interlock is implemented.

The user selected literal sampled voltage reproduction for the bench stage. Future source intent is the square of a raw/downsampled microvolt recording from another region, with approximately 2 ms features and reported electrode impedance around 5 kohm. Squared-unit conversion/gain, preprocessing order, electrode material/area/return, duration, charge/polarization limits and recovery interruptions remain unresolved. Do not silently substitute pulse modulation or add recovery. See [CONTINUOUS_MODE.md](CONTINUOUS_MODE.md).

## Bench evidence: preserve these distinctions

[BENCH_RESULTS.md](BENCH_RESULTS.md) is the evidence register; [raw bench-session notes](validation/2026-10-23/follow-bench/bench-session.json) retain the pasted serial transcript.

- User reported USB upload of the bench sketch, then an absent scope display, then working HOLD and passing shutdown after STOP/30-second checks were requested. Exact cause, numerical output and timing were not supplied. The pasted 1.65 V HOLD STATUS shows code 3607, output enabled, no fault and zero sampling counters as expected for HOLD.
- Equipment: Keysight DSOX1204G and passive probes only. An unloaded, deliberately earth-referenced functional check was allowed; actual resistor presence and wiring were not independently observed. This does not establish floating or 5.1 kohm loaded noise performance.
- NI is programmed in LabVIEW, with a reported 20 kHz system clock. **BNC-2110 physical AO1** is the known connection; the actual DAQ device, AO rate and physical-channel mapping remain unknown.
- The next suggested input was a verified 10 Hz triangle, initially 0.2-3.0 V for rail headroom. No resulting FOLLOW STATUS, PNG/CSV capture, measured noise/transfer/latency, or full hardware acceptance was supplied. Instructions to export a figure are not evidence that a figure was received.
- No biological validation or numerical electrode settings are established. A frozen valid NI level is indistinguishable from intentional DC. A hung MCU/SPI can defeat software cleanup; mode-switch transients and missed dispatch require physical characterization.

## Software checks and publication scope

Both targets compiled again on 2026-12-04 with the explicit bundled library: discrete **68,988 program / 26,580 global-RAM bytes**; bench **49,996 / 5,460**. The existing production-core FOLLOW host suite passed **24,790 checks**, including all ADC codes, strict command/line handling, HOLD, STOP/pending callbacks, timeout, fault acknowledgment, ADC/setup/timer failures, overrun and cycle wrap. It does not simulate the regular engine or validate peripherals. Target EEPROM layout assertions are retained from October.

[BUILD_AND_TEST.md](BUILD_AND_TEST.md) gives commands. The current [reconciliation record](validation/2026-12-04/reconciliation.json) links logs/options, source/library hashes, history/identity checks and unperformed work. Historical manifests intentionally describe their original state, including earlier uncommitted files and removed paths. No upload or physical measurement is part of the December publication.

## Exact next continuation

1. Clone/pull the repository, inspect `git status`, branch and HEAD, and read AGENTS.md plus this handoff. Preserve any newer user work.
2. For FOLLOW commissioning: identify the real NI model, verify input extrema/start-stop transients before IN0, retain a complete 30-second FOLLOW STATUS/capture with actual grounding/load/settings, then perform loaded noise comparisons. Record failures as well as passes. Use a dummy load; distinguish passive/grounded functional results from differential/floating results.
3. For discrete code work: select one A1-A9 reliability task within the new user's request, state the still-needed policy choices, and test the affected behavior. Do not broaden a documentation reconciliation into a firmware rewrite.
4. Keep future scaling/recovery/electrode work separate from the bench feature and preserve immutable attachments. Never claim tests from chat narration alone.

A copyable new-chat request is in [LOCAL_CODEX_START.md](LOCAL_CODEX_START.md).
