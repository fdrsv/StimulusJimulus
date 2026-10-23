# Opening task for a later local Codex session

Open the actual workspace root and paste the task below. These notes were reconciled on 2026-10-23; recheck the environment and preserve later changes.

---

We are developing **StimulusJimulus**, a reliability-first electrical-stimulation firmware for original Teensy 3.5 StimJim hardware.

Read AGENTS.md, START_HERE.md, docs/HANDOFF.md, docs/SOURCE_AUDIT.md, and docs/BUILD_AND_TEST.md. Read docs/CONTINUOUS_MODE.md before NI-DAQ design decisions. Inspect actual source/library and validation records rather than relying on chat claims.

The current development sketch at reconciliation was ino/StimulusJimulus/StimulusJimulus.ino, SHA-256 a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114. It implements BIPHASIC_SQUARE, trimmed DEF syntax with legacy aliases, direct first train launch, improved counted completion, no 200 ms DOUT clamp, slot force-on, explicit waveform mode validation, nominal train occupancy checks, and EEPROM v4. Preserve these changes. The v3 attachment under reference/ is older, not the current source. Separate stock/step/version sketch folders were removed after backup verification; use the canonical file and Git history for future revisions.

The bundled stimjim/ hardware library has metadata version 0.17. Repository sync restored the existing `https://github.com/fdrsv/StimulusJimulus` history; `main` tracks `origin/main`. The fetched base `1f57fd942de7f1a5c25a984efa0df60c9c616d61` has 19 commits; `ef3dcf0` records the pure sketch rename before vNext promotion. Recheck current branch/commit/dirty state; flashed identity remains unknown. The real Teensy target build passed using CLI 1.3.1 / Teensy 1.60.0 / Arm GNU 11.3.1, USB Serial / 120 MHz / Faster (-O2), with the explicit bundled library. It reported 68,988 bytes program storage and 26,580 bytes globals, plus a library architecture metadata warning. Exact logs/options and source hashes are in docs/validation/2026-10-23/. There was no flashing or bench validation.

Open findings remain: trigger ISR preparation/printing; STOP blocked by pending confirmation; confirmed 4129-byte image against 4096-byte EEPROM; Gaussian sample/cleanup delays and underestimated occupancy; live edit/cache/dependency divergence; silent busy ticks and incomplete duration-train completion; numeric/DAC/timer/buffer validation; startup voltage calibration sweep; and global channel/output ownership. Current mode/period/DOUT/count fixes must not be mistaken for resolution of these other findings.

Agreed future work includes bounded prepared triggering for Open Ephys and two independent simultaneous experiments with defined update boundaries. FIRE is proposed, not supported. NI-DAQ continuous following remains unimplemented; literal reproduction versus pulse modulation is unresolved. Do not remove/subtract baseline or add recovery phases silently.

First orient without changing firmware:

1. Recheck Git state, current sketch/library hashes, installed toolchain, and any newer validation. Do not require GitHub access merely to inspect local files; preserve unrelated edits.
2. Report source differences from the recorded current sketch and reassess A1-A9 with actual symbols. Keep attachment-only history separate from current behavior.
3. Separate source findings, target layout assertions, full target compilation, bench measurements, and experiment validation. Avoid repeating a successful unchanged build unless new concerns justify it.
4. Give a concise current-state summary and the next bounded task within the user's request. No automatic flashing is part of orientation.

---

## Follow-up examples

These are separate possible tasks, not instructions to implement all automatically:

- Repair confirmation-independent STOP and define abort/disarm/retrigger behavior; make EEPROM serialization fit with an explicit v3/v4 compatibility policy.
- Fix Gaussian onset/occupancy and duration/count completion semantics, validate actual train occupancy, and handle timer failures before bench timing work.
- Design immutable prepared state and a bounded trigger launch path for the exact Open Ephys hardware and numerical latency/acceptance requirements.
- Design per-channel ownership, timers/SPI arbitration, update boundaries, and local stop/grounding for two experiments.
- Resolve the NI model, command waveform, and continuous-reproduction versus modulation decision from CONTINUOUS_MODE.md before selecting a following architecture.
