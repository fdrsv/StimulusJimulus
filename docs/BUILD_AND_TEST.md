# Local build, validation, and continuation

## Located environment and actual result (2026-10-23)

This workspace is now the existing `https://github.com/fdrsv/StimulusJimulus` repository, with `main` tracking `origin/main`; it contains one canonical development sketch and the bundled library. Exact source hashes are in [SOURCE_AUDIT.md](SOURCE_AUDIT.md) and the [manifest](validation/2026-10-23/source-manifest.json).

| Item | Observed value |
| --- | --- |
| Development sketch | `ino/StimulusJimulus/StimulusJimulus.ino` |
| Hardware library used | Explicit workspace `stimjim/`; metadata 0.17; generated dependency file points to its header |
| Arduino IDE | Installed package.json reports 2.3.7; IDE was not launched for this check |
| Arduino CLI | Bundled 1.3.1, commit `08ff7e2b`, build date 2025-08-28 |
| CLI executable | `C:/Users/fdrsv/AppData/Local/Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe` |
| CLI configuration | `C:/Users/fdrsv/.arduinoIDE/arduino-cli.yaml` |
| Teensy package | `C:/Users/fdrsv/AppData/Local/Arduino15/packages/teensy/hardware/avr/1.60.0` |
| Compiler | Arm GNU Toolchain 11.3.Rel1, GCC 11.3.1 (20220712), under `packages/teensy/tools/teensy-compile/11.3.1/arm/bin/` |
| Selected target/options for this check | `teensy:avr:teensy35:usb=serial,speed=120,opt=o2std,keys=en-us` (Teensy 3.5, USB Serial, 120 MHz, Faster/-O2, US English) |
| Build result | **PASS**, CLI exit 0; 68,988/524,288 bytes program storage; 26,580/262,136 bytes global RAM; 235,556 bytes reported remaining |
| Warning | Library metadata says `architectures=teensy`; platform FQBN architecture is `avr`. CLI warns about compatibility; explicit bundled library nevertheless compiles for this Teensy target |
| Hardware/flash | Physical PCB revision, wiring/load, connected device/port, and flashed source/options remain unestablished |

The original build record used the former version-suffixed sketch path; the reviewed source bytes were subsequently promoted unchanged to `ino/StimulusJimulus/StimulusJimulus.ino`. The second build of this stable Arduino sketch name/path also passed with identical program/global RAM totals; its exact result is in `sync-target-build.txt`. These options were selected for compilation, not recovered from a flashed device. RAM figures are static build output, not measured stack/interrupt headroom. Source/lib byte identity was checked again after documentation edits.

## Reproduce the build without upload

From the workspace root in PowerShell, with the same installed toolchain:

```powershell
$cliPath = 'C:\Users\fdrsv\AppData\Local\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
$taskBuildPath = Join-Path $env:TEMP ('StimulusJimulus-build-' + [guid]::NewGuid().ToString('N'))
$env:ARDUINO_BUILD_CACHE_PATH = Join-Path $taskBuildPath 'cache'
& $cliPath --config-file 'C:\Users\fdrsv\.arduinoIDE\arduino-cli.yaml' compile `
  --fqbn 'teensy:avr:teensy35:usb=serial,speed=120,opt=o2std,keys=en-us' `
  --library 'C:\Users\fdrsv\StimulusJimulus\stimjim' `
  --build-path $taskBuildPath `
  --build-property 'recipe.hooks.postbuild.1.pattern=' `
  --warnings all `
  'C:\Users\fdrsv\StimulusJimulus\ino\StimulusJimulus'
```

The blank postbuild hook suppresses the package's Teensy Loader launch; normal compilation/linking and size reporting remain enabled. No upload option or port was passed. Existing IDE/package/user configuration was read, not edited; no dependencies were installed. Paths are machine-specific. The CLI/compiler were installed but not on PATH.

Keep the explicit library selection to avoid silently resolving another installed `Stimjim.h`. Inspect build dependencies when moving machines. Open only this sketch directory; the old stock/step/version directories have been removed and the immutable attachment remains outside the canonical sketch directory. Prior setup notes refer to `stimjimPulser.ino` and sometimes a different GUI/protocol; they are historical guidance, not the current sketch selection or a dependency lock. MarinM GUI compatibility is unestablished; Python GUI setup is unnecessary for CoolTerm.

## Evidence retained

| Record | What it establishes |
| --- | --- |
| [target-build.txt](validation/2026-10-23/target-build.txt) | Original vNext-path build: executable/arguments, temporary build/cache path, warning, flash/RAM summary, and exit 0 |
| [sync-target-build.txt](validation/2026-10-23/sync-target-build.txt) | Build of the consolidated stable sketch path using the same reviewed vNext bytes |
| [build.options.json](validation/2026-10-23/build.options.json) and [sync-build.options.json](validation/2026-10-23/sync-build.options.json) | CLI-generated target/options before and after path consolidation |
| [environment.json](validation/2026-10-23/environment.json) | Observed versions, core-file hashes, and bundled-header dependency evidence |
| [eeprom-layout.cpp](validation/2026-10-23/eeprom-layout.cpp) | Slot/header declarations extracted unchanged from the reviewed sketch plus target static assertions |
| [eeprom-layout.txt](validation/2026-10-23/eeprom-layout.txt) | Successful Arm target `-fsyntax-only` layout/capacity check; no code execution |
| [eeprom-layout-first-attempt.txt](validation/2026-10-23/eeprom-layout-first-attempt.txt) | Failed initial object-writing attempt due to temporary-path permission denial; successful retry wrote no object |
| [source-manifest.json](validation/2026-10-23/source-manifest.json) | Historical pre-sync inventory; removed version paths intentionally remain in this record |
| [repository-manifest.json](validation/2026-10-23/repository-manifest.json) | Current canonical sketch/library/reference hashes and consolidation checks |

The layout check confirms `WaveSquare=12`, `WaveBiphasicSquare=24`, `WaveGauss=32`, `TrainSpec=16`, `Slot=36`, and `EepromHeader=24`. Installed Teensy 3.5 `E2END+1` is 4096. Complete persistence is **24 + 3600 + 5 + 100 + 400 = 4129 bytes**, exceeding capacity by **33 bytes**. SAVE/LOAD were not exercised. Do not trust persistence until serialization/capacity/validation are repaired; a successful flash/RAM build does not check this dynamic EEPROM image.

No stub compilation, host runtime simulation, flashing, hardware measurements, or experiment validation was performed in this reconciliation. The original handoff's host layout estimate remains historical; this session separately confirms the sizes with the actual target compiler.

## Pin mapping and startup before bench work

Bundled `Stimjim.h` defines IN0=22, IN1=23, LED0=21, LED1=20, overriding the sketch's fallback macros. DOUT is explicitly Teensy pin 15, historically reported as rear GPIO10. Physical mapping/board revision still needs verification.

Startup behavior is now source-confirmed: library begin performs ADC/current calibration; the sketch repeats those routines and calls `getVoltageOffsets()`. That library function enables voltage mode on both channels and sweeps the DAC before grounding. Characterize startup/reset with experimental electrodes disconnected. Record exact source/library hashes (or restored Git revisions), board, load/wiring, chosen options, and any subsequent flashed version.

## CoolTerm and current command examples

The unchanged supplied profile specifies COM5, 9600 baud, 8/N/1, Line Mode, LF Enter/NumPadEnter, Local Echo on, CTS/DTR/XON flow control off, and AutoConnect/AutoReconnect on. Its capture directory is an old machine-specific path. Select the actual device port and capture destination. The parser finishes commands on LF and ignores CR. USB serial working at 9600 despite `Serial.begin(256000)` is a historical user observation, not a measured timing guarantee. One application should own the port.

For a chosen dummy-load test using current syntax:

```text
HELP
DOUT enabled=1 width=500us
DEF slot=5 type=BIPHASIC_SQUARE ch=0 mode=I amp1=100uA dur1=200us gap=50us amp2=-100uA dur2=200us
DEF slot=6 type=TRAIN base=5 period=10ms count=3
SHOW 6
ARM 6
RUN
STOP
```

These amplitudes illustrate syntax, not experiment settings. Expected source behavior is one marker for the train, first phase launched directly, then nominal 10 ms onset spacing and final waveform cleanup. Exact timing/charge requires measurement. For a fresh independent abort test, ensure no confirmation is pending: that state currently blocks STOP. STOP retains the armed slot and trigger maps. A separate planned test must explicitly exercise the pending-confirmation defect.

Legacy `DEF WAVE` / `DEF TRAIN` still parse. Waveform `mode=V|I` is now required; unit suffixes remain required, while full numeric/range validation is incomplete. Global zero DOUT width leaves the existing width; slot zero inherits. FIRE/FOLLOW are unsupported commands.

## Bench acceptance work (not yet performed)

Choose numerical tolerances from the experiment before declaring a pass. Measure actual load voltage/current and DOUT; markers do not prove delivery. Use a measurement arrangement preserving output isolation.

| Check | Exercise and measure | Current source status |
| --- | --- | --- |
| Startup/reset | Calibration transients, final ground/disarm, no stored-protocol autorun | Voltage sweep confirmed; unmeasured |
| Square/Gaussian | Amplitude/polarity/offset, duration, sample spacing, marker skew, cleanup | Implemented; Gaussian sample/cleanup delays remain |
| Biphasic | Signs, phases, positive/zero gap, mode transitions, grounding, delivered signed charge | Implemented; no sign/balance enforcement; unmeasured |
| Counted trains | Counts 1/3; immediate first launch; cadence; final pulse completion and busy release | Improved source path; exact timing and missed-tick behavior unmeasured |
| Duration trains | Duration below/equal/above a period; last pulse and busy release | Periodic expiration, inconsistent short-duration behavior, truncation risks remain |
| Occupancy | Periods below/equal/above actual waveform occupancy, including Gaussian and edited bases | Nominal check only; equality/order and stale-dependency risks remain |
| DOUT | 50us/500us/5ms widths, global/slot combinations, one marker per program, zero and timer-failure cases | Clamps/force-on bug fixed in source; hardware floor/limits unmeasured |
| Trigger | Expected edge rates with serial traffic/Gaussian arming, latency/jitter, acceptance/rejection | ISR preparation/printing remains; busy edges silently ignored |
| Abort | All waveform phases/train gaps, pending confirmations, subsequent trigger behavior | Pending-confirmation defect remains; latency unmeasured |
| Parser/limits | Partial/nonfinite/overflow values, slots/references, DAC range, timer range, overlong lines | Partial validation only |
| Live edits | Armed/active/base redefine/erase and LOAD; cache/reference consistency | No immutable publication/ownership policy |
| Persistence after repair | High slots/overrides, power cycle, corrupt/incompatible/truncated images | Oversize v4 image remains; v3 migration absent |
| Independent channels | Concurrent distinct programs, local update/stop, bus/timer stress | Absent |
| NI following | Baseline/noise/resolution, excursions, clipping, latency/jitter, stale/lost source, two streams | Requirements unresolved; implementation absent |

Removing the DOUT clamp does not establish support for every positive interval. Define supported limits and timer-failure behavior. Keep planned checks separate from measured passes, and capture failed checks too.

## Home/lab continuation

The existing GitHub history is restored from `https://github.com/fdrsv/StimulusJimulus`; local `main` tracks `origin/main`. Record branch/commit/dirty state, preserve local work, and use this repository for transfer. With a clean checkout on the intended branch, `git pull --ff-only` avoids an unexpected merge; inspect divergence instead of discarding changes. Match core/compiler/library versions on both machines. Edit `ino/StimulusJimulus/StimulusJimulus.ino` in place and use commits/tags for revisions. `git log --follow -- ino/StimulusJimulus/StimulusJimulus.ino` follows its original history. Local backups and generated build outputs are ignored; project notes, library, and reference material are tracked.

For each bench session record date/machine, source and library identities, toolchain/options, physical PCB, load/wiring, flashed revision, commands/input signal, captures/measurements, passed/failed/unperformed checks, unresolved decisions, and next action. The reconciliation build was compile-only and establishes no flashed-device identity.
