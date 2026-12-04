# StimulusJimulus analog-follow bench prototype

Current documentation reconciliation: **2026-12-04**. See [BENCH_RESULTS.md](BENCH_RESULTS.md) for software checks versus user-reported results, [REMAINING_ISSUES.md](REMAINING_ISSUES.md) for F1-F8, and [HANDOFF.md](HANDOFF.md) for new-chat continuation.

## Purpose and status

Dedicated resistor-load feasibility firmware: [StimulusJimulusFollowBench.ino](../ino/StimulusJimulusFollowBench/StimulusJimulusFollowBench.ino), with the production state/parser logic in `FollowBenchCore.h`. Open this sketch directory alone. The regular `ino/StimulusJimulus/StimulusJimulus.ino` and bundled hardware-library files remain unchanged. These are separate operating programs, not numbered versions of one sketch.

The prototype maps **IN0 / Teensy pin 22 / A8 to channel 0 voltage output**, nominally **0-3.3 V input to 0-3.3 V output**, at **20,000 updates/s**. Channel 1 remains grounded. Each run ends after **30 seconds**; repeat using an explicit command. It has no EEPROM, digital trigger routing, automatic boot run, squaring, smoothing, downsampling, recovery, or source heartbeat.

User choices for this stage: NI-DAQ programmed in LabVIEW, a 20 kHz system clock, 2 ms meaningful excursions for later work, existing 0-3.3 V range, dedicated bench firmware, and a differential/isolated probe. Start with a 10 Hz sawtooth. The exact NI model and whether its AO itself is hardware-clocked at 20 kHz remain unestablished.

**Bench loads only; no stimulating electrodes or biological preparation.** The main performance protocol uses a resistor dummy load; the limited passive/unloaded functional check is described separately below. Compilation and host tests are software evidence. Subsequent user reports and pasted device output are recorded separately in [bench-session.json](validation/2026-10-23/follow-bench/bench-session.json); they do not establish peripheral timing/noise performance or complete hardware acceptance.

Current commissioning report: the user uploaded the bench firmware over USB and has a Keysight DSOX1204G with passive probes only. An initially unloaded, deliberately earth-referenced HOLD check was suggested using one probe, with its tip on OUT0 center and ground clip on that channel's return. This differs from the floating/differential noise protocol below. After an initial absent display, the user reported operation working and shutdown passing in response to the STOP/30-second timeout instructions. Numeric voltage, scope captures, exact settings, and the display fix were not supplied. NI connection is now identified as **BNC-2110, physical AO1**; the underlying DAQ model, connector mapping, and actual AO update rate remain unknown. Next verify the NI waveform before connecting IN0 and attempt FOLLOW. The source/check manifest remains the earlier implementation snapshot; subsequent reports are in the bench-session record.

## Wiring and commissioning

1. Disconnect the stimulating electrodes and other experimental connections from both SJ output channels. Fit approximately **5.1 kOhm** across channel 0's isolated output and its matching return. A 1% resistor rated at least 0.25 W is sufficient for the requested test voltage; record its measured resistance. Leave channel 1 unused.
2. Before connecting NI to SJ, use the scope to verify the NI waveform's actual minimum, maximum, reset overshoot/undershoot, task start/stop behavior, and reference. Set a **0-3.3 V, 10 Hz sawtooth** without a negative offset. Verify the NI generation rate; its acquisition/system clock does not establish its AO capabilities.
3. Connect NI analog output to SJ **IN0 BNC center** and the appropriate NI AO reference to that BNC's input/control-side reference. The original schematic directly connects this input to pin 22/A8; confirm the physical board and connector labels. The input path provides no voltage-range conversion. Do not apply negative or excessive voltage, or assume software can protect the ADC from overrange. Stop if the measured NI signal is outside the verified input range.
4. Connect the **differential probe across the isolated channel 0 output pair**, in parallel with the resistor. Set the scope/probe input to high impedance, not 50 Ohm. Preserve the output's isolation: do not connect an ordinary probe ground, NI AO ground, or another grounded instrument to either output lead. Follow the differential probe's input/common-mode ratings and attenuation instructions.
5. To compare input/output timing, measure NI on another suitable scope input referenced only to the control side, while keeping the SJ output measurement differential. Never join the isolated output return to NI ground through a second probe.
6. Flash only after selecting the bench sketch, Teensy 3.5, and the recorded build options. Start with the dummy resistor attached. The banner identifies **FOLLOW BENCH ONLY** and boot status should be grounded IDLE or a reported setup FAULT. There is no voltage sweep calibration; `Stimjim.begin()` still performs the library's grounded ADC/current calibration. Startup and mode-change transients remain bench checks, not guarantees.

At 3.3 V across 5.1 kOhm the ideal resistor current is approximately 0.647 mA and dissipation 2.14 mW. This calculation describes the resistor bench load, not an electrode-current prediction or biological setting.

## Initial passive-probe triangle check

This is the current functional check with the user's available passive probes, separate from the loaded, floating noise protocol above. No electrodes; channel 1 output unused. An external output resistor can remain absent for this first waveform check, but loaded performance is then untested. The passive probe intentionally earth-references OUT0's return. Measuring NI simultaneously with another ordinary probe also joins its reference through the scope's common earth; that is part of this grounded bench configuration, not an isolation-preserving measurement.

1. Keep NI disconnected from SJ. Generate a **10 Hz triangle, initially 0.2-3.0 V**, with 1.6 V offset and 1.4 V peak amplitude (2.8 V peak-to-peak). This proposed first-connection range leaves margin at the ADC rails; the nominal firmware mapping remains 0-3.3 V. If supported by the actual DAQ, use continuous hardware-timed AO at 20,000 samples/s, 2,000 samples per triangle period. A 20 kHz acquisition/system clock alone does not establish AO timing.
2. Measure the physical BNC-2110 AO1 jack on the scope before attaching SJ: passive probe tip on center, clip on shell, DC coupling, matched probe attenuation, around 1 V/div and 10 ms/div. Verify minimum/maximum and start/stop behavior stay within 0-3.3 V. The BNC-2110 is a connector block, not the DAQ model. Confirm which LabVIEW physical channel drives this jack; some DAQ/connector combinations remap the AO labels. See [NI's AO connection guidance](https://knowledge.ni.com/KnowledgeArticleDetails?id=kA00Z000000kKpfSAE&l=en_US).
3. Send SJ STOP. Stop NI generation and set its AO1 output to 0 V before connecting. Use a regular BNC cable **BNC-2110 AO1 to SJ IN0**, center-to-center and shield-to-shield. No series resistor is called for by this connection. Move the scope probe back to SJ OUT0, tip on center and clip on that same output's return/shell.
4. Restart the verified NI triangle. Send `TIMING OFF`, then `FOLLOW`. Observe the output; it should nominally reproduce the triangle voltage. After a few seconds send `STATUS`, and retain its full reply and scope evidence. Expect FOLLOW/output enabled, increasing samples near 20,000/s, zero ADC misses/start failures/timer failures/overruns, and normally no rail hits with the proposed headroom. This is the first real test of the ADC pipeline; HOLD did not exercise it.
5. FOLLOW expires after 30 seconds. Send STOP when done, then stop NI generation separately. If FAULT occurs, retain STATUS before attempting another run; STOP acknowledges the latch. No noise, latency, reference accuracy or loaded acceptance follows solely from seeing a triangle.

## Commands

Use one uppercase command per LF-terminated line. CR is ignored, matching the existing terminal workflow. No confirmation prompts exist.

| Command | Behavior |
| --- | --- |
| `HELP` | Configuration, commands, and limitations |
| `FOLLOW` | Start the fixed 20 kHz follower; stay grounded until the first valid sample is written |
| `HOLD voltage=1.65V` | Hold a constant DAC level without input sampling or the sample timer; V/mV units required; 0-3.3 V inclusive |
| `STOP` | End both timers, stop the input ADC, ground both outputs, clear LEDs/timing pin, and acknowledge a fault |
| `STATUS` | Read a brief atomic snapshot, then print outside the timing-critical path |
| `TIMING ON` / `TIMING OFF` | Optional pin 15 callback-duration pulses; default OFF; no pulses during HOLD |

FOLLOW and HOLD require IDLE; they reject BUSY without replacing or extending a run. Faults reject restart until STOP, and persistent setup problems will fault again. Last-fault history remains visible after acknowledgment. TIMEOUT returns to IDLE and requires an explicit new run. No periodic serial reporting occurs; use STATUS manually, preferably after a quiet noise capture.

Example:

```text
STATUS
HOLD voltage=0V
STATUS
STOP
HOLD voltage=1.65V
STOP
HOLD voltage=3000mV
STOP
FOLLOW
STATUS
STOP
```

Valid HOLD syntax includes decimal/scientific notation with V or mV. Missing units, malformed/partial numbers, NaN/infinity, overflow/underflow, hexadecimal syntax, negative values, values over 3.3 V, and unexpected arguments are rejected without changing the output. Lines exceeding 95 characters or containing invalid controls/NUL are discarded through the next LF; the retained prefix never executes. A subsequent complete STOP line works normally.

STATUS reports state and `output_enabled`, per-run `samples`, callback count, ADC min/max (NA before any valid sample), low/high rail counts, ADC misses/start failures, timer failures, overruns, maximum callback duration and tick interval, elapsed milliseconds, timing-pin setting, last stop reason, and last fault. `last_applied_dac` retains the last active command even after grounding; it does not imply output is still enabled. `last_stop_reason` is historical while a new run is active. A rail count can be a legitimate sawtooth endpoint or clipping; it is not an overvoltage detector.

## Sampling, completion, and fault behavior

- Installed ADC library **9.1**, ADC0, 12-bit, nominal 3.3 V reference, averaging disabled, medium conversion and sampling speeds. Calibration finishes in setup. No ADC configuration/calibration runs in the timer callback.
- FOLLOW starts one conversion while grounded and arms the 30-second timer before the 50 us sample timer. Each callback consumes the completed preceding conversion, writes its mapped DAC code, then starts the next conversion. There is no wait loop for an unfinished conversion. Output mode enables only after the first valid DAC write. Input-to-output latency includes this pipeline, ADC/SPI/settling, and relative NI/SJ clock phase; measure it rather than assuming zero delay.
- Mapping uses a prepared maximum DAC code and bounded integer arithmetic. All 4096 ADC codes are within the validated DAC range. With the bundled nominal `0.4574 mV/code`, the maximum is DAC code 7215, approximately 3.30014 V before gain/offset errors. HOLD converts directly at DAC-code precision rather than first rounding to integer mV. Voltage offsets are set to zero; no claim of calibrated absolute output accuracy is made.
- Nominal ADC input step is about **0.806 mV**, DAC step about **0.457 mV**. Actual noise, effective resolution, reference drift, and gain/offset need measurement. Near 3.3 V, the actual ADC reference may cause clipping; calibration cannot recover clipped data. Input conditioning is a later decision based on the observed endpoint behavior.
- STOP and command transitions preserve/mask IRQ state around shared hardware access. Sample and run timers share priority, preventing timeout from interrupting a DAC transaction and allowing that old callback to re-enable output afterward. Pending callbacks see inactive state and perform no output writes.
- Elapsed-time reporting uses an atomic millisecond counter read; it avoids this Teensy core's `micros()` helper, which unconditionally re-enables IRQs. The 30-second lease uses IntervalTimer and callback timing uses DWT, independently of that reporting clock.
- The bundled driver's mode-control GPIO writes are sequential. Source order passes through high impedance when switching ground to voltage, and briefly through current mode when switching voltage to ground. The analog effects are unmeasured; capture enable/STOP/timeout transitions separately rather than including them in steady-state noise.
- An incomplete conversion, failed conversion start/setup, invalid ADC result, failed timer start, or callback exceeding 50 us grounds outputs and latches FAULT. Fault cleanup and last-cause reporting do not print inside ISRs. Every run is also bounded by a separate 30-second timer; HOLD does not run the 20 kHz timer.
- DWT cycle accounting includes interrupt preemption during the callback. Maximum tick interval is diagnostic: delayed/missed timer dispatch is not completely detected by the callback-duration limit. Enable pin 15 timing pulses on the input/control-side reference only when measuring timing; turn them OFF for quiet-noise comparisons.

The existing SPI driver performs hardware polling; an overrun can be detected only after those operations return. A hung CPU/SPI peripheral may prevent cleanup, and a frozen-but-valid NI voltage is indistinguishable from intentional DC. Floating/disconnected input is not reliably detected. USB loss does not prove NI failure. There is no independent hardware kill or source-validity interlock in this prototype. The 30-second limit does not make this firmware suitable for electrodes.

## Noise and transfer measurements

Use the same resistor, differential probe/attenuation, bandwidth, acquisition mode, and scope sample rate for comparisons. Record all settings and the probe/instrument baseline; inadequate probe sensitivity can dominate a small noise measurement. Keep TIMING OFF and avoid serial traffic during quiet captures. Repeated timer-free HOLD captures are the comparison for ADC/20 kHz activity, not proof that all digital circuitry is electrically quiet.

| Condition | Measurement purpose |
| --- | --- |
| Probe/instrument baseline, connected according to probe instructions | Instrument noise floor and environmental pickup |
| HOLD at 0 V, 1.65 V, 3.0 V | Fixed-DAC offset and noise without input sampling/update traffic |
| FOLLOW with NI held at 0 V, 1.65 V, 3.0 V | Added source, input/reference, ADC quantization/noise, and update activity |
| FOLLOW with the 10 Hz 0-3.3 V sawtooth | Monotonic transfer, scale/clipping, staircase, reset settling, and relative delay |
| FOLLOW with TIMING ON, as a separate capture | Callback duration/period and relationship to output updates |

After startup/level settling, measure mean offset plus RMS and peak-to-peak residual noise over a stated bandwidth. For the ramp, align input/output in time and distinguish deterministic slope/staircase/quantization from residual noise; exclude/report the reset transition separately. Capture startup, enabling, STOP, and timeout transients as separate events. Do not call a large reset edge or deterministic step random noise. Choose scope sampling/bandwidth consistently so aliasing does not masquerade as low-frequency noise.

Record date/machine, source/library hashes or flashed commit, board/NI models, LabVIEW generation configuration and actual AO rate, resistor/wiring, scope/probe settings, captures, offset/RMS/peak-to-peak values, transfer error, rail/clipping behavior, reset settling, latency/jitter, STATUS counters, and failures/unperformed checks.

Acceptance for this first bench stage: monotonic reproduction within the observed quantization/calibration limits, 20 kHz update timing without ADC misses or callback overruns during a full run, and demonstrated STOP/30-second grounding. No numeric noise or latency pass threshold has been chosen; establish them from these measurements. Passing this stage does not validate squared neural-waveform reproduction or recovery.

## Reproduce software checks

Use the same target options as the regular sketch: CLI 1.3.1, Teensy package 1.60.0, Arm GNU 11.3.1, USB Serial, 120 MHz, Faster/-O2. Substitute `ino/StimulusJimulusFollowBench` in the command in [BUILD_AND_TEST.md](BUILD_AND_TEST.md), retain the explicit workspace `stimjim/` library selection, and suppress the Teensy Loader postbuild hook for compile-only work. ADC 9.1 is supplied by that installed package.

Host tests run the actual `FollowBenchCore.h` engine, command parser, and line receiver with deterministic fake hardware:

```text
python tests/run_follow_bench_host.py --cxx /path/to/clang++
```

GCC also works. The runner recognizes Zig as a compiler frontend. This workstation installed Zig 0.15.2 only under ignored `.build/host-tools` (no global compiler change); with access to that directory, `python tests/run_follow_bench_host.py` discovers it. To reproduce that optional local installation: `python -m pip install --target .build/host-tools ziglang==0.15.2`. The runner never installs dependencies automatically. Compiler/build caches and test executables remain under ignored `.build/`.

Historical implementation evidence is under [validation/2026-10-23/follow-bench/](validation/2026-10-23/follow-bench/target-build.txt): target build log/options, host log, source/check manifest, and the initial host runner failure (incorrect Zig version flag, corrected before tests ran). Fresh publication checks are in [validation/2026-12-04/reconciliation.json](validation/2026-12-04/reconciliation.json): both real target builds passed and the existing host suite passed 24,790 checks. These distinguish software validation from qualitative user reports and unperformed loaded/floating FOLLOW/noise/timing acceptance. The host suite does not exercise the regular discrete engine.
