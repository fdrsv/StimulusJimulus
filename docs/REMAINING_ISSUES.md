# Remaining issues and decision register

Status reconciled **2026-12-04**. These are open findings, not fixes made by this publication. Source evidence for the regular engine is [SOURCE_AUDIT.md](SOURCE_AUDIT.md); measured/reported evidence is [BENCH_RESULTS.md](BENCH_RESULTS.md).

## Regular discrete firmware

| ID | Open issue / consequence | Bounded next action and required evidence |
| --- | --- | --- |
| A1 | Trigger ISR performs arming, Gaussian generation and serial output; busy edges are silent | Define trigger acceptance/latency requirements; prepare immutable state outside ISR, add accepted/rejected accounting, then measure latency under load |
| A2 | Pending Y/N confirmation blocks STOP; dispatched STOP retains trigger maps | Make STOP independently dispatchable; define cancel/disarm/retrigger behavior and test every phase, gap and confirmation state |
| A3 | 4129-byte EEPROM v4 image exceeds 4096 bytes; incomplete semantic/load validation | Design bounded serialization including header/overrides and explicit v3/v4 migration or rejection; preserve agreed slot count; prove full size and corruption/range handling |
| A4 | Gaussian sample 0 waits one dt; cleanup is later than nominal dur; train occupancy is underestimated | Define onset/completion precisely, correct scheduling/occupancy together, and capture first/last samples and cleanup |
| A5 | Armed/active/base edits and LOAD can diverge from prepared buffers/dependencies | Define edit boundaries and immutable active state; stop or stage LOAD and invalidate dependent caches safely |
| A6 | Busy ticks silently extend counted trains; duration expiry can truncate or be followed by phase-2 reactivation | Choose onset-window versus hard-cutoff duration semantics; cancel all affected state, handle misses, measure counts/cadence/endpoints |
| A7 | Partial numeric/range validation, overlong-line truncation and ignored timer-start failures | Validate full syntax, finite/DAC/timer bounds and actual occupancy before publication; fault-inject allocation/start failures and malformed input |
| A8 | Regular setup explicitly sweeps both voltage outputs | Choose calibration policy and record startup/reset transients with electrodes disconnected |
| A9 | Shared runtime, grounding, buffers, markers and SPI prevent independent protocols | Define per-channel ownership, bus/timer budgets, local stop/update boundaries and marker/trigger allocation |

Regular firmware has no strict prepared FIRE or bench fault-latch contract. FOLLOW engine tests do not cover this code. A2/A3 are suggested early reliability tasks because they are concrete existing failures; no implementation order or compatibility policy is silently selected here.

## Continuous bench firmware and commissioning

| ID | Remaining issue / unknown | Next evidence or decision |
| --- | --- | --- |
| F1 | No retained real FOLLOW run, ADC timing or complete 30-second counter record | Run the verified NI triangle; retain input/output captures and STATUS before/after timeout, including sample count, misses, overruns, callback duration and tick gap |
| F2 | BNC-2110/AO1 identifies the connector block, not the DAQ; actual AO rate/mapping unknown | Record the NI MAX device model, LabVIEW physical channel, connector mapping and hardware-timing configuration |
| F3 | Nominal 3.3 V ADC reference / DAC slope are not calibrated absolute accuracy; rails cannot identify overvoltage | Verify NI extrema/transients before IN0; measure offset, gain, full-scale clipping and drift; choose conditioning from evidence |
| F4 | No loaded/floating noise results or numeric noise acceptance threshold | Compare instrument baseline, HOLD and FOLLOW at DC/ramp levels under fixed bandwidth; record 5.1 kohm load, probe model/attenuation and grounding; choose thresholds from measurements |
| F5 | Independent clocks, pipeline delay and analog settling; no anti-alias input conditioning established | Measure latency/jitter/staircase and shortest-feature transfer; decide bandwidth/filtering/synchronization explicitly |
| F6 | Frozen valid NI voltage and disconnected input are not reliably detected; hung MCU/SPI/calibration can defeat cleanup | Define source-validity/interlock/watchdog requirements before broader use; software timeout is not an independent hardware shutdown |
| F7 | Sequential library mode GPIO writes pass through intermediate modes; stop/enable transients unmeasured | Capture boot, enable, STOP, timeout and fault transitions separately from steady-state noise |
| F8 | No current/charge feedback, squaring, electrode characterization or recovery implementation | Keep the current program for bench loads; separately specify signal units/gain, electrodes/return, polarization/charge limits and recovery/feature-interruption policy |

Callback-duration checks run after driver operations return. Maximum tick gap is diagnostic, not complete detection of missed timer dispatch. Twelve-bit nominal input quantization is about 0.806 mV; this does not establish microvolt reproduction. HOLD/shutdown were user-reported as working, but no numeric scope captures were supplied.

## Decisions still required

- **Discrete:** exact Open Ephys interface, numeric latency/jitter budget, trigger acceptance/busy policy, train-duration semantics, active-edit rules, and EEPROM compatibility/migration.
- **Future independent channels:** timer/SPI/marker allocation, local output ownership, and update boundaries. Selecting both channels today is one shared protocol.
- **Continuous experiment:** explicit conversion of squared raw/downsampled microvolt recordings to an output voltage, preprocessing order and clipping/baseline policy, actual NI hardware/timing, electrode material/area/return and duration, current/charge limits, and recovery ownership. The requested sampled-voltage bench mapping does not settle these later choices.

Do not remove a baseline, add recovery phases, substitute pulse modulation, reduce slot count, or claim hardware/experiment acceptance as an incidental documentation or refactoring change.
