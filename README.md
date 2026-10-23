# StimulusJimulus

Deterministic electrical-stimulation firmware for original Teensy 3.5 StimJim hardware.

The canonical sketch is [ino/StimulusJimulus/StimulusJimulus.ino](ino/StimulusJimulus/StimulusJimulus.ino). It contains the reviewed vNext firmware: SQUARE, GAUSS, BIPHASIC_SQUARE, train wrappers, the unit-aware CLI, and configurable DOUT markers. Edit this file in place and use Git commits for versions.

## Project files

- [START_HERE.md](START_HERE.md): current state and reading map.
- [docs/HANDOFF.md](docs/HANDOFF.md): requirements, implementation status, and next work.
- [docs/SOURCE_AUDIT.md](docs/SOURCE_AUDIT.md): source evidence and unresolved reliability issues.
- [docs/BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md): exact toolchain/options, build records, and bench checks.
- [docs/CONTINUOUS_MODE.md](docs/CONTINUOUS_MODE.md): unresolved NI-DAQ following design.
- [stimjim/](stimjim/library.properties): bundled StimJim hardware library, metadata version 0.17.
- [reference/attachments/](reference/SHA256SUMS.txt): immutable baseline, historical setup notes, and terminal profile.
- [Historical CLI cheatsheet](reference/stimjim_cheatsheet_extended3.pdf): preserved upstream PDF; consult the current sketch HELP and project notes for current syntax.

## Build and evidence

Open only `ino/StimulusJimulus/` as the Arduino sketch. Use Teensy 3.5 with the explicit bundled `stimjim/` library. The recorded environment is Arduino CLI 1.3.1, Teensy package 1.60.0, and Arm GNU 11.3.1; selected options are USB Serial, 120 MHz, and Faster (-O2). Full commands and compile results are in [BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md).

Compilation is separate from hardware validation. Current open issues include a 33-byte EEPROM image overflow, trigger ISR preparation/printing, confirmation-blocked STOP, Gaussian/duration-train timing, and live-edit consistency. Independent concurrent channels and NI-DAQ following are not implemented. No flashed-device identity or bench timing validation is established by these build records.

## Git history and synchronization

Repository: [fdrsv/StimulusJimulus](https://github.com/fdrsv/StimulusJimulus). Local `main` tracks `origin/main`. The existing history is retained, including firmware revisions before the original folder move. A pure rename precedes the vNext update so the sketch history remains easy to follow:

```text
git log --follow -- ino/StimulusJimulus/StimulusJimulus.ino
```

The former stock/step/version sketch folders were removed from the working tree. One immutable reference `.ino` remains outside the canonical sketch directory for provenance. Setup/profile duplicates were consolidated into matching reference attachments; the upstream PDF was preserved. A verified pre-sync snapshot remains under ignored `.local-backups/`. Generated Arduino outputs are also ignored; firmware, library, notes, and reference material are tracked together.
