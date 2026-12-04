# StimulusJimulus: start here

Reconciled **2026-12-04** against source, Git history and retained evidence. Use the repository and current files as the continuation package; chat claims and sketch filenames alone do not establish implementation or flashed identity.

## Two active sketches

| Program | Open this directory | Read before use |
| --- | --- | --- |
| Discrete vNext | `ino/StimulusJimulus/` | [DISCRETE_MODE.md](docs/DISCRETE_MODE.md) |
| Continuous bench | `ino/StimulusJimulusFollowBench/` | [FOLLOW_BENCH.md](docs/FOLLOW_BENCH.md) |

Only one program is installed on a board at a time. These are separate purposes, not numbered copies. The regular sketch implements square/Gaussian/biphasic waveforms, trains, unit-aware definitions, triggers and DOUT; the bench sketch implements 20 kHz single-channel voltage following and fixed HOLD tests with 30-second runs. The hardware target is original Teensy 3.5, bundled library metadata 0.17; physical PCB revision remains unverified.

## Read in this order

1. [HANDOFF.md](docs/HANDOFF.md): current state, source identities and next action.
2. The guide for the selected sketch above.
3. [BENCH_RESULTS.md](docs/BENCH_RESULTS.md): distinguish software checks, user reports and missing measurements.
4. [REMAINING_ISSUES.md](docs/REMAINING_ISSUES.md) and [SOURCE_AUDIT.md](docs/SOURCE_AUDIT.md): open defects and source findings.
5. [BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md): compile/test reproduction; no implicit upload.

Also available: [firmware history](docs/FIRMWARE_HISTORY.md), [future continuous design](docs/CONTINUOUS_MODE.md), [new-chat opening task](docs/LOCAL_CODEX_START.md), and [development rules](AGENTS.md).

## What is established

- Regular vNext SHA-256 remains `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114`. It matches promotion `a74b527`; the bundled library and references are preserved.
- Both real target builds passed again on 2026-12-04: discrete 68,988 program / 26,580 global-RAM bytes; bench 49,996 / 5,460. FOLLOW host checks passed 24,790 assertions. See [current evidence](docs/validation/2026-12-04/reconciliation.json).
- The complete regular EEPROM v4 image is 4129 bytes against 4096 available. This is an open defect, not a successful persistence test.
- The user reported bench upload, working HOLD and passing shutdown checks. Raw CLI text exists, but no exact flashed hash, scope captures, numerical voltage/noise/latency or FOLLOW results were supplied.
- Bench equipment: Keysight DSOX1204G, passive probes only, BNC-2110 physical AO1, LabVIEW and reported 20 kHz system clock. The actual NI DAQ model and AO timing/mapping remain unknown.

## Next work

For continuous commissioning, verify the NI output before IN0 connection, then retain a full FOLLOW STATUS and input/output captures with load/grounding/settings. The proposed first triangle is 10 Hz, 0.2-3.0 V; firmware mapping remains nominally 0-3.3 V. No electrodes. Loaded/floating noise acceptance is still pending.

For discrete reliability work, use the A1-A9 register. Confirmation-blocked STOP and EEPROM overflow are concrete early candidates; train-duration, trigger and independent-channel policies require explicit decisions. Do not infer prepared FIRE, independent experiments or experiment-ready following from current feature names.

For transfer to another machine, clone/pull this repository and check branch/commit/dirty state. Do not copy the old reference attachment over either canonical target. [reference/SHA256SUMS.txt](reference/SHA256SUMS.txt) fingerprints immutable attachments; historical pre-consolidation manifests intentionally retain removed filenames.
