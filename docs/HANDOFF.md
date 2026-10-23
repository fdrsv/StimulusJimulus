# StimulusJimulus project handoff

## Purpose and authority

Build a deterministic, human-readable stimulation engine for neuroscience experiments on original Teensy 3.5 StimJim hardware. Reliability and explicit timing take priority over features. Preserve the `StimJim`/`Stimjim` hardware-library API names.

**Current reconciliation: 2026-10-23.** The original notes accurately described the supplied reference attachment, but several statements were stale for this local workspace. Direct comparison found a later development sketch containing the approved pulse/CLI changes. Source controls implementation status; neither chat claims nor a banner establishes successful validation.

| Item | Current evidence |
| --- | --- |
| Development sketch | `ino/StimulusJimulus/StimulusJimulus.ino` |
| Sketch identity | 59,417 bytes; 1,587 LF-terminated lines; SHA-256 `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114` |
| Historical attachment | `reference/attachments/stimJimParametricPulser(20261023-000645).ino`; 51,549 bytes; 1,345 CRLF-terminated lines; SHA-256 `3d0188098caa859588102c8a7c6e644c27b3156e4178f0346279d83abb7b3064` |
| Hardware library | Bundled `stimjim/src/Stimjim.h` and `.cpp`; metadata version 0.17, hardware v0.17; hashes in SOURCE_AUDIT.md |
| Git and flash identity | `https://github.com/fdrsv/StimulusJimulus`; `main` tracks `origin/main`. Fetched base `1f57fd942de7f1a5c25a984efa0df60c9c616d61` has 19 commits; pure rename `ef3dcf0` preserves sketch ancestry. Use Git for current commit/dirty state. Library upstream revision and flashed firmware remain unknown |
| Toolchain/build | Arduino IDE 2.3.7; CLI 1.3.1; Teensy package 1.60.0; Arm GNU 11.3.1. Target build passed; options, warning, and logs in BUILD_AND_TEST.md |

The [source manifest](validation/2026-10-23/source-manifest.json) records the pre-sync file inventory. The [repository manifest](validation/2026-10-23/repository-manifest.json) records the consolidated paths. Separate local stock/step/version folders were removed after backup verification; original remote history and immutable reference bytes were retained.

## Agreed requirements versus current implementation

| Topic | User decision / intended direction | Current development sketch |
| --- | --- | --- |
| Project name | StimulusJimulus | Implemented in banner/help/comments; library API names preserved |
| Biphasic pulse | Explicit phase 1 + gap + phase 2, usable as train base | Implemented as BIPHASIC_SQUARE; gap may be zero; grounding occurs between phases; timing/charge unmeasured |
| DEF syntax | `DEF slot=... type=...`, including `type=TRAIN` | Implemented; legacy `DEF WAVE` / `DEF TRAIN` aliases and `type=BIPHASIC` also parse |
| Train onset | First pulse at onset, then onset-to-onset period | First base launch occurs directly in RUN; counted final launch releases train scheduling while waveform completes. Gaussian first DAC sample still waits one `dt`; cadence/skew unmeasured |
| DOUT minimum | Remove enforced 200 ms minimum | Software clamps removed; default remains 200 ms; LED minimum remains 100 ms |
| DOUT slot override | Force-on works even with global DOUT off | Global early return removed from pulse routine; effective slot state governs calls |
| Definition validation | Explicit mode/units, valid references and occupancy, bounded numeric/DAC/timer values | Waveform mode required and unit suffixes checked; nominal period/base check added. Full numeric/DAC/timer and actual occupancy checks remain incomplete |
| Real-time triggering | Precompute/pre-arm with a small deterministic firing path | Absent: trigger RUN re-arms and calls printing RUN in ISR; no accepted/rejected counters |
| Two experiments | Independent channels, concurrent distinct protocols, adjustable while running | Absent: one global program and shared output/cache/marker ownership |
| NI continuous mode | Explore continuous command input with baseline and feature excursions | Absent: IN0/IN1 are digital edge triggers; experiment interpretation remains open |

Legacy aliases are observed implementation, not an independently settled compatibility policy. Do not silently remove them or treat their historical retention as a new user requirement.

## Current application model

- 100 slots (0-99) store SQUARE, GAUSS, BIPHASIC_SQUARE, or TRAIN. Commands include HELP, DEF, ARM, RUN, STOP, LIST, SHOW, DOUT, TRIG, TRIGOFF, SAVE, LOAD, ERASE, and Y/N. Strict `FIRE` and `FOLLOW` are unsupported; invalid TRIG actions can fall back to RUN because parse errors are ignored.
- ARM selects one global slot and prepares Gaussian tables. RUN executes on channel 0, 1, or both. Selecting both supplies one shared protocol, not independent execution.
- Gaussian model: `amp * exp(-((t-dur/2)^2)/(2*sigma^2)) + vo`. `N=floor(dur/dt)+1`, maximum 4096; two fixed int16 tables occupy 16 KiB. First sample is written at one `dt`; nominal cleanup is `(N+1)*dt` after event setup, excluding overhead.
- Trains reference one defined waveform. Count takes precedence if both count and duration are given. Period is checked against square width, summed biphasic durations, or nominal Gaussian `dur` only at train definition. Duration completion retains periodic expiration checks and differs from the improved counted completion.
- DOUT requests one 3.3 V marker per standalone waveform or whole train on Teensy pin 15 (reported GPIO10). Positive short widths are no longer clamped, but the supported hardware timing range is unmeasured. Zero global width leaves the previous setting; zero slot width inherits the global width.
- EEPROM v4 serializes raw definitions and DOUT settings/overrides with CRC. v3 images are rejected without migration. Boot and CLI LOAD disarm; trigger maps are not persisted. Capacity, validation, and live-LOAD defects remain.
- STOP ends all timers, grounds both channels, and forces DOUT low when dispatched. It retains the armed slot and trigger maps; a later trigger can start again. Pending confirmation prevents STOP dispatch.

## Current syntax and timing expectation

For a deliberately selected dummy-load check (example amplitudes are not experiment settings):

```text
DEF slot=5 type=BIPHASIC_SQUARE ch=0 mode=I amp1=100uA dur1=200us gap=50us amp2=-100uA dur2=200us
DEF slot=6 type=TRAIN base=5 period=10ms count=3
SHOW 6
ARM 6
RUN
STOP
```

With unchanged definitions, successful timer allocation, and no occupied ticks, phase-1 onsets are intended near 0, 10, and 20 ms relative to first launch. RUN writes the first waveform before starting the periodic train timer, so setup contributes to the first-to-second interval; DOUT precedes analog writes. The final counted waveform remains busy until its completion callback, without an extra train period. These are source expectations requiring measurement. `gap=0us` still includes grounding/mode/SPI work between phases. No phase-sign or charge-balance enforcement exists.

## Outstanding work and decisions

The original requests remain: closed-loop Open Ephys integration; two independent experiments with live changes; and shorter DOUT markers. The pulse/CLI/DOUT changes now exist in source and need bench validation. No implementation order across the remaining features was agreed.

1. Address concrete reliability gaps: confirmation-independent STOP, bounds-safe EEPROM serialization with migration policy, timer failure handling, and explicit startup calibration behavior. SOURCE_AUDIT.md records existing behavior; this reconciliation fixes none of those source defects.
2. Resolve actual waveform occupancy and train onset/completion semantics, including Gaussian sampling and duration termination. Reject/report unschedulable or missed launches; validate numeric syntax and DAC/timer ranges before publishing definitions.
3. Design immutable prepared state and a bounded trigger launch path. Open Ephys board/output revision, wiring, acceptance/busy policy, and numerical latency/jitter targets remain unknown. A main-loop event latch alone does not establish low latency. Proposed `FIRE` syntax is not finalized.
4. For two experiments, provide per-channel prepared/active state, update boundaries, timer/SPI arbitration, local grounding/stop, trigger routing, and marker allocation. A second channel mask does not provide this.
5. For NI-DAQ following, read [CONTINUOUS_MODE.md](CONTINUOUS_MODE.md). Literal continuous reproduction versus pulse amplitude/rate modulation is unresolved; do not subtract baseline or add recovery phases silently.

## Evidence and next resume point

This reconciliation reviewed the current sketch, source differences, bundled library, installed core, and toolchain; updated notes; and retained validation records. The real target build passed: 68,988 bytes program storage and 26,580 bytes globals. Separate target-compiler assertions confirm `Slot=36`, `EepromHeader=24`, and **4129 serialized bytes versus 4096-byte capacity**. Compilation does not resolve persistence or prove timing.

The repository sync promotes the same reviewed vNext bytes to the stable sketch path and tracks the library/docs/reference material. It changes no vNext waveform logic or bundled library content. No flashing, physical measurements, or experiment validation occurred. Historical user observations remain separate: 3.3 V TTL worked with proper grounding and a Keysight source; GPIO10 mapped empirically to Teensy pin 15, GPIO11 to pin 14; TTLs from the closed-loop system were used. No raw captures or latency distribution accompany these reports.

Next session: recheck file identities and Git state, read the build record and A1-A9 findings, then take the user's selected bounded reliability or feature task. See [LOCAL_CODEX_START.md](LOCAL_CODEX_START.md).
