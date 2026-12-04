# Current-source reconciliation and audit

## Authority and source identity

Reviewed **2026-10-23** in `C:/Users/fdrsv/StimulusJimulus`. This audit now describes the local development sketch. The earlier audit described only the unchanged reference attachment. Source comparison supersedes its absent-feature conclusions for the current sketch; historical attachment conclusions remain valid for that file.

**Publication reconciliation, 2026-12-04:** the regular sketch/library hashes still match this audit, so A1-A9 remain open. Both targets compiled again; FOLLOW host checks passed, and user-reported bench upload/HOLD/shutdown are now separated from unperformed FOLLOW/noise/timing measurements. See [DISCRETE_MODE.md](DISCRETE_MODE.md), [REMAINING_ISSUES.md](REMAINING_ISSUES.md), [BENCH_RESULTS.md](BENCH_RESULTS.md), and the [current check record](validation/2026-12-04/reconciliation.json). This publication does not claim repairs to the regular engine.

| Role | Path | Raw identity |
| --- | --- | --- |
| Current development sketch | `ino/StimulusJimulus/StimulusJimulus.ino` | 59,417 bytes; 1,587 LF lines; SHA-256 `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114` |
| Reference attachment | `reference/attachments/stimJimParametricPulser(20261023-000645).ino` | 51,549 bytes; 1,345 CRLF lines; SHA-256 `3d0188098caa859588102c8a7c6e644c27b3156e4178f0346279d83abb7b3064` |
| Bundled library header | `stimjim/src/Stimjim.h` | SHA-256 `19371fbbaacfc54d2c34aa9bf1188df6599c2f9f67676ad49b192a3e199c41cb` |
| Bundled library source | `stimjim/src/Stimjim.cpp` | SHA-256 `282cf8c4abea4fa6961f30f1cea444d3f7eeae2eeea3acaf633c645bfb1eac3a` |
| Library metadata | `stimjim/library.properties` | Version 0.17; describes hardware v0.17; SHA-256 `f788652e9ff342abb8c27a358acac95417ddf9c00b7927b6bc3965d0cc7777b7` |

At the initial reconciliation this folder had no Git metadata. Repository sync then fetched `https://github.com/fdrsv/StimulusJimulus`, based local `main` on `origin/main` at `1f57fd942de7f1a5c25a984efa0df60c9c616d61`, and retained all 19 existing commits. Commit `ef3dcf0` is a content-preserving rename from `stimJimParametricPulser/stimJimParametricPulser.ino` to the stable path above; the subsequent update promotes the exact reviewed vNext bytes. Use `git status` and `git rev-parse HEAD` for current identity. Library upstream revision, flashed version, and physical board revision remain unknown. The explicit `--library` build used this bundled header, as confirmed by the compiler dependency file.

All six pre-sync local sketches, library files, and four attachments are fingerprinted in the historical [source-manifest.json](validation/2026-10-23/source-manifest.json). The former stock/step1-step3 files had earlier interfaces/features; step4 and the reference normalize to identical code except two comment labels. Repository sync removed those separate sketch folders and the version-suffixed vNext folder after verifying their exact bytes against the ignored pre-sync ZIP. Current paths/hashes are in [repository-manifest.json](validation/2026-10-23/repository-manifest.json). The reference attachment remains byte-identical and outside the canonical sketch directory. Upstream setup/profile duplicates are consolidated into the matching reference attachments, and the upstream cheatsheet PDF is preserved under `reference/`.

Line references below are one-based in the current sketch unless a library/core path is named. Use symbols if the source changes.

**Separate bench addition, 2026-10-23:** `ino/StimulusJimulusFollowBench/` now implements limited analog voltage following and HOLD measurements on a resistor load. This audit and its absence/fault findings refer to the unchanged **regular** sketch. The bench target has separate parser/state/timers and does not repair A1-A9 in the regular firmware. See [FOLLOW_BENCH.md](FOLLOW_BENCH.md) for its behavior, software checks, and unperformed hardware validation.

## Capability reconciliation

These are source findings. Successful target compilation is recorded separately; no bench behavior was validated.

| Item | Reference v3 | Current sketch and evidence | Remaining limit |
| --- | --- | --- | --- |
| Project name | StimJim ParametricPulser | StimulusJimulus in comment/banner/help, lines 2, 1124, 1245 | Library API intentionally retains StimJim/Stimjim |
| Biphasic object | Absent | `WaveBiphasicSquare` 67; launch/state machine 736-788; DEF 1012, 1536; permitted train base 1087 | No sign/balance enforcement; interphase grounding affects real timing |
| Trimmed DEF | Absent | `DEF slot=... type=...` dispatch 1421-1578 | Legacy WAVE/TRAIN and BIPHASIC aliases remain; compatibility policy not newly decided |
| Explicit mode | Missing/invalid mode could default to V | `modeSeen`/`modeOk` 1446-1447, 1475, 1522 reject missing/invalid waveform mode | Does not repair other numeric validation |
| First train launch | After one period | `run_armed()` launches directly at 894 before train timer at 911 | Gaussian sample 0 still waits `dt`; first-to-second interval includes timer setup ordering |
| Count completion | Extra tick after last launch | 839-847 release train timer at last launch; 903-915 handle count=1 | `eventRunning` remains busy until waveform cleanup; duration mode differs |
| DOUT minimum | Seven 200 ms clamps | Removed from effective width, pulse, load, override storage, and parser paths (377, 385, 521, 967, 1364, 1492) | Default is still 200 ms; widths have timer limits; zero has inherit/no-change semantics |
| DOUT force-on | Pulse routine still gated on global enable | `dout_pulse()` has no global gate; callers use `dout_effective_enabled()` (371-392) | Needs global/slot combination measurements |
| Period/base validation | No occupancy check | `waveform_total_us()` 977 and `def_train()` 1084 reject undefined/nonwave bases, zero period, period shorter than nominal occupancy | Equal periods accepted; Gaussian occupancy underestimated; edits can invalidate checks |
| EEPROM | Version 3 | Version 4 at 219; BIPHASIC=3 and TRAIN=4 in enum 52 | v3 rejected without migration; capacity defect persists |
| Strict prepared firing | Absent | Still absent: trigger action parser 267 accepts ARM/RUN only | Invalid action parse result is ignored in TRIG; do not send FIRE as an alias |
| Independent channels | Absent | Still absent: global armed/busy/cache state, global grounding | Both-channel mask means the same program on both |
| NI following | Absent | Still absent: IN0/IN1 digital interrupts at 1289-1292; no external-input sampling engine | Output-monitor ADCs are separate hardware functions |

## Timing, busy, abort, and fault semantics

- **Square/biphasic onset:** analog setup/write happens directly in waveform launch. DOUT rises before analog setup. Square and phase timers start after writes. Biphasic phase 1 ends by grounding both channels; a positive gap is timed after that work; phase 2 sets mode/writes and starts its timer. A zero requested gap still incurs grounding/mode/SPI work.
- **Gaussian onset/completion:** launch sets mode but writes no sample; sample 0 is sent on the first timer callback. N samples are sent, then a further callback grounds outputs. See A4.
- **Counted train:** direct first launch; later callbacks attempt one waveform per period. The periodic timer is started after first-wave setup, so the first interval includes that ordering. Last successful launch ends train scheduling, while waveform busy/cleanup continues. Count=1 starts no train timer.
- **Duration train:** when `dur <= period`, one immediate waveform is allowed to finish, even if longer than `dur`. Otherwise expiry is checked on train ticks, not at an independent exact deadline. Train state can outlive the last waveform, and expiry can ground an active one. See A6.
- **Busy/trigger acceptance:** ARM/RUN reject while either busy flag is true. Trigger callbacks silently ignore busy edges. No accepted/rejected/missed-event accounting or defined queue exists. DOUT can outlast analog busy and is not included in the busy gate.
- **Abort:** dispatched STOP ends waveform/train/DOUT timers, grounds both channels, forces DOUT low, and clears LEDs. It does not disarm or disable trigger maps. Pending confirmation blocks dispatch; serial-command-to-ground latency is unmeasured.
- **Faults:** timer start results are ignored; no general latched-fault/reporting policy exists. Output/marker activation can precede failed cleanup scheduling. Successful compilation supplies no fault-response guarantee.

## Open findings A1-A9

### A1. Trigger ISR still performs preparation and printing

`trigger0_handle()` / `trigger1_handle()` (1213 / 1226) call `arm_slot(s, true)` and `run_armed()`. Gaussian arming executes `compute_gauss_table()` (625), including `exp()` and conversions. RUN emits serial slot information (861 / 867 / 918). An ARM trigger also computes Gaussian tables. Quiet ARM does not make the full trigger path bounded. Busy edges return silently. Prepared immutable state and a defined acceptance policy remain required.

### A2. STOP is still blocked by pending confirmation

`loop()` blocks commands at 1338-1342 before STOP dispatch at 1350. An overwrite/erase prompt prevents the abort handler from being reached. STOP's intended immediate behavior in HELP is therefore incomplete. It needs independent dispatch and a measured latency budget; stopping does not itself disable future triggers.

### A3. EEPROM overflow is confirmed with the target compiler

`eeprom_save()` (465) serializes raw slots plus all DOUT settings/overrides. Version 4 did not shrink the image: the Gaussian member still determines the union size.

| Component | Target-compiler bytes |
| --- | ---: |
| EepromHeader | 24 |
| 100 Slot objects, each 36 bytes | 3600 |
| Global enable and width | 5 |
| 100 slot mode overrides | 100 |
| 100 slot width overrides | 400 |
| **Complete image** | **4129** |
| **Teensy 3.5 capacity** | **4096** |
| **Excess** | **33** |

On 2026-10-23 Arm GNU 11.3.1, with `__MK64FX512__` and installed Teensy 1.60.0 `<avr/eeprom.h>`, accepted assertions for these sizes and `E2END+1=4096`. See [probe source](validation/2026-10-23/eeprom-layout.cpp) and [result](validation/2026-10-23/eeprom-layout.txt). This supersedes the earlier host-only layout estimate with a target ABI check; it does not execute SAVE/LOAD.

`hdr.bytes` is payload-only (4105), not the complete 4129-byte image; load ignores it. SAVE/LOAD have no image-capacity guard. Loading validates header identity and CRC but not all definition semantics/ranges/references. Raw union/padding bytes are persisted and CRC'd, coupling the format to layout. A version bump and CRC do not fix capacity. Design serialization deliberately, including migration/rejection behavior; do not silently reduce the agreed slot count. v3 headers currently fail the exact v4 version check and load defaults.

### A4. Gaussian timing still differs from nominal duration

`begin_gauss_event()` (791) does not write sample 0. `gauss_isr()` (657) first writes at `dt`, sends N samples, then grounds on the next callback. Ideal cleanup is `(N+1)*dt` after setup, excluding overhead. For `dur=1ms`, `dt=100us`, N=11: first sample at 100 us and cleanup at 1.2 ms. A Gaussian train now launches immediately, but its first sample does not.

The new `waveform_total_us()` returns only Gaussian `dur`, so a 1 ms period passes validation for this 1.2 ms event. Correct onset/completion and actual occupancy together before relying on the train-period check.

### A5. Live definitions and prepared runtime still diverge

DEF, confirmed overwrite/erase, SAVE, and LOAD have no general busy guard. Overwriting armed/base definitions does not comprehensively invalidate Gaussian preparation or dependent trains. Trains read live base definitions at each launch. Period checks occur only at definition and are not comprehensively repeated by ARM/RUN after a base edit. CLI LOAD (1352) replaces definitions and disarms without first stopping active execution. Immutable active snapshots, bounded staging/publication, and dependency invalidation remain absent. Do not describe current edits as independent on-the-fly experiment updates.

### A6. Nominal validation and counted completion only partly repair train timing

`train_tick_isr()` (815) still silently skips a scheduled opportunity while `eventRunning` is true (837). The new period check rejects `period < nominal occupancy`, but accepts equality without accounting for callback order, SPI, or timer rearming. Gaussian occupancy is underestimated (A4); stale dependencies can bypass even the nominal check (A5). Counts decrement only on successful launches, so skipped ticks can extend a counted train without reporting missed scheduled onsets.

The counted extra-period hold is fixed: last launch ends the train timer and leaves its waveform to complete (839-847). Duration-mode expiry remains checked before the event busy check (826-834) and grounds outputs. It can truncate an overlong waveform while leaving the waveform timer and `eventRunning` active. A later biphasic callback can restore phase-2 output mode after this grounding because duration expiry does not cancel that state machine. This is a source risk, not an observed bench result. With short `dur <= period`, no train timer is started and the first waveform completes regardless of `dur` (907-915). Define duration as an onset window or hard cutoff, then make scheduling/completion consistent and observable.

### A7. Numeric, DAC, timer, and buffer validation remain incomplete

Waveform mode validation is fixed, but `strtoul`/`strtod` helpers (273-353) do not consistently require full numeric consumption, finite values, or safe conversion bounds. Several command fields use `atoi`, and parse failures for count, trigger edge/action, or DOUT fields are ignored. Unknown tokens are skipped; an overlong serial line is silently truncated (1584) and the retained prefix can execute. Amplitudes are integer mV/uA and then cast to int16 DAC codes without representability checks. Frequency reciprocal rounding and signed deadline comparisons also need range limits. Biphasic total-duration overflow is checked, but that does not establish timer feasibility or charge balance.

Every `IntervalTimer.begin()` result is ignored, including biphasic phase transitions. Installed core `cores/teensy3/IntervalTimer.h:59-63` rejects zero, excessive periods, and too-few cycles; allocation can also fail (`IntervalTimer.cpp:46-61`). The KINETISK core supplies four timer channels. The sketch declares five timer objects, but ordinary single-program execution needs up to three simultaneously (DOUT + one waveform + train); declaration count alone is not exhaustion evidence. Measured callback/SPI budgets and a future independent-channel allocation plan are still missing. The two Gaussian tables alone occupy 16 KiB; full-build global RAM is recorded separately.

### A8. Startup voltage sweep is confirmed in the bundled library

The library is now available for inspection. `StimJim::begin()` calls ADC and current calibration (`Stimjim.cpp:43-44`), with its voltage-calibration call commented out. Sketch `setup()` repeats ADC/current calibration and explicitly calls `getVoltageOffsets()` at 1296 before final grounding/disarm at 1300-1302.

`StimJim::getVoltageOffsets()` (`Stimjim.cpp:235-268`) enables voltage mode on both outputs and sweeps DAC values -100 through 99, then restores grounding. Thus startup is not electrically quiet according to source. Output transients and duration remain unmeasured. Characterize startup/reset with experimental electrodes disconnected and record the chosen calibration policy before bench/experiment claims.

### A9. Shared output ownership still prevents independent experiments

`groundAllOutputs()` (396) affects both channels, including biphasic gaps/completion. One armed slot, shared Gaussian buffers, global train/event state, DOUT, and a shared SPI interface remain. Channel selection supplies one protocol on a mask. Independent protocols require per-channel prepared/active ownership, scheduling/SPI arbitration, local stop/grounding, defined update boundaries, triggers, and marker allocation.

## Pin and dependency evidence

- Bundled `Stimjim.h:46-49` defines **IN0=22, IN1=23, LED0=21, LED1=20**. The sketch includes it before its fallback macros, so the fallback IN0=2/IN1=3 and LED0=13/LED1=14 are not used in this build.
- DOUT is explicitly Teensy pin 15 at sketch line 45. GPIO10-to-pin-15 and GPIO11-to-pin-14 remain historical user mappings, not new wiring measurements.
- Library `readAdc(channel, line)` monitors output voltage/current sense through the external ADC (header 81-83; source 140 onward). Its bipolar monitor ranges do not establish a permissible external-BNC command range.
- In the regular sketch, digital edge handling is the only input engine. The separate bench target uses ADC0 on IN0 pin 22/A8; actual FOLLOW peripheral/wiring/transfer acceptance still needs captures and STATUS evidence. HOLD does not exercise that input path.
- `library.properties` uses `architectures=teensy`, while the installed Teensy package FQBN uses architecture `avr`; CLI emits a compatibility metadata warning. With the explicit bundled library, compilation nevertheless succeeds. This is not a generic AVR hardware compatibility claim.

## Checks and limits

Performed on 2026-10-23: inventory/hash of source and references; full current-sketch/library review and normalized source comparison; installed-core inspection; successful real target build with CLI 1.3.1 / Teensy 1.60.0 / Arm GNU 11.3.1; target-only layout assertions; documentation/link and unchanged-source checks. [BUILD_AND_TEST.md](BUILD_AND_TEST.md) records exact options and retained logs.

The first layout attempt failed to write its temporary object due to permissions; its diagnostic is retained. The successful retry used `-fsyntax-only`, which evaluates target layout assertions without writing an object. No stub build or host runtime simulation is presented as hardware evidence. No flashing, pin measurements, timing/load/charge measurements, or experiment validation occurred. No source finding above was repaired by reconciliation or repository consolidation. The source audit applies unchanged to the promoted vNext bytes.
