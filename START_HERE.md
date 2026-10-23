# StimulusJimulus: start here

Reconciled against the local files on **2026-10-23**. The original notes described an attachment-only handoff. This workspace also contains a newer development sketch and the StimJim hardware library. The attachment remains historical reference.

## Current development source

Open [StimulusJimulus.ino](ino/StimulusJimulus/StimulusJimulus.ino). Its directory and primary sketch filename match. It is the most advanced local revision by source comparison; filenames and modification times alone do not establish release order or what is flashed.

- Sketch SHA-256: `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114`.
- Bundled hardware library: [stimjim/](stimjim/library.properties), metadata version **0.17**, describing hardware v0.17. Physical board revision remains unverified.
- Git repository: [fdrsv/StimulusJimulus](https://github.com/fdrsv/StimulusJimulus). Local `main` tracks `origin/main`; all 19 commits from the fetched history remain ancestors. Future versions belong in Git commits, not separate sketch folders.

The current sketch implements SQUARE, GAUSS, and BIPHASIC_SQUARE; trimmed `DEF slot=... type=...` syntax; immediate first train launch; counted-train completion without an extra period; removal of the 200 ms DOUT clamp; slot force-on over global DOUT-off; explicit waveform mode validation; and a nominal train-period check. EEPROM is version **4**.

Strict prepared triggering, independent concurrent channels, and NI-DAQ following remain unimplemented. Trigger ISRs still prepare/print, pending confirmations block `STOP`, and the full EEPROM image exceeds capacity. Gaussian timing, duration-train completion, timer failures, numeric validation, and live edits also need work. See [SOURCE_AUDIT.md](docs/SOURCE_AUDIT.md).

## Reading map

| File | Purpose |
| --- | --- |
| [AGENTS.md](AGENTS.md) | Development rules and evidence expectations |
| [HANDOFF.md](docs/HANDOFF.md) | Agreed requirements, current implementation, and next work |
| [SOURCE_AUDIT.md](docs/SOURCE_AUDIT.md) | Current source evidence, attachment comparison, and open findings |
| [BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md) | Located toolchain, actual build result, commands, and bench checklist |
| [CONTINUOUS_MODE.md](docs/CONTINUOUS_MODE.md) | NI-DAQ proposal and unresolved experiment choices |
| [LOCAL_CODEX_START.md](docs/LOCAL_CODEX_START.md) | Opening task for a later session |
| [Validation records](docs/validation/2026-10-23/source-manifest.json) | Exact source fingerprints; neighboring files contain build/layout evidence |
| [Reference checksums](reference/SHA256SUMS.txt) | Fingerprints for the four unchanged attachments |

## Reference and validation boundaries

`reference/attachments/stimJimParametricPulser(20261023-000645).ino` remains unchanged. It is EEPROM v3, lacks biphasic support, uses legacy DEF syntax, delays the first train pulse, and enforces the old DOUT minimum. The former `ino/stimjimPulser_step4/` differed from that attachment only in comments and line endings. Stock, step1-step4, and the version-suffixed vNext folders were removed during consolidation. Their exact local bytes are in the ignored pre-sync backup; the original firmware revision history remains in Git. Only `ino/StimulusJimulus/` is a development sketch directory.

On 2026-10-23 the current sketch compiled successfully with the real Teensy core: **68,988 bytes program storage; 26,580 bytes global RAM**. The target compiler separately confirmed a **4129-byte EEPROM image against 4096 bytes**. Compilation does not validate persistence or timing. See [BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md) for exact versions/options and the metadata warning.

Repository sync moved the original tracked sketch in a pure rename commit, then replaced its baseline content with the reviewed vNext bytes. Setup notes/profile are consolidated under `reference/attachments/`; the upstream cheatsheet PDF is preserved under `reference/`. The bundled library and immutable references retain their original bytes. No flashing, hardware measurements, or experiment validation occurred.
