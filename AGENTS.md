# StimulusJimulus development guidance

StimulusJimulus is a deterministic electrical-stimulation firmware project for the original Teensy 3.5 StimJim hardware. Use **StimulusJimulus** as the project name. Preserve existing `StimJim`/`Stimjim` library API identifiers unless an actual API change is intended.

## Source and scope

- For substantial firmware work or a new session, read `docs/HANDOFF.md` and `docs/SOURCE_AUDIT.md`; use `docs/BUILD_AND_TEST.md` for builds and bench work, and `docs/CONTINUOUS_MODE.md` for NI-DAQ following.
- The supplied baseline is `reference/attachments/stimJimParametricPulser(20261023-000645).ino`. It lacks changes earlier assistant messages claimed were implemented. Do not treat chat claims, proposed commands, or this project name as proof of implementation.
- Inspect the actual local checkout, applicable instructions, canonical sketch, hardware library, and current branch/commit. Preserve later work if it exists; the reference attachment is not a request to revert it.
- The 2026-10-23 reconciliation identifies `ino/StimulusJimulus/StimulusJimulus.ino` as the current local development sketch and `stimjim/` as the bundled hardware library. See `docs/SOURCE_AUDIT.md` for identities and validation limits; the reference attachment describes an older implementation.
- The repository is now `https://github.com/fdrsv/StimulusJimulus`, with local `main` tracking `origin/main`. The original history was fetched from `1f57fd942de7f1a5c25a984efa0df60c9c616d61`; a pure rename preserves sketch ancestry. Recheck branch/commit/dirty state in each session; the flashed revision is still unknown.
- Keep reference attachments unchanged and outside the canonical sketch directory. Use Git history for revisions of the active sketch instead of accumulating numbered copies.

## Engineering expectations

- Reliability and explicit timing take priority over features. Define onset, completion, busy/trigger acceptance, abort, and fault behavior.
- Prepare sampled waveforms outside the firing path. Timing-critical callbacks must remain bounded: no serial printing, CLI parsing, dynamic allocation, or Gaussian table generation. Existing violations are documented, not endorsed.
- Use bounded buffers and measured memory/timer budgets. Check the full serialized EEPROM image against actual capacity, including header and overrides.
- Require explicit units and output mode for new definitions; validate full numeric syntax, finite/range-safe values, representable DAC codes, waveform occupancy, and referenced definitions before publishing runtime state.
- Treat independent channels as separate execution state and output ownership. Channel selection alone does not supply independence; shared grounding, buffers, SPI access, timers, markers, and active edits all need consideration.
- Distinguish digital trigger input from possible ADC capability. Neither the current development sketch nor the attached baseline implements FOLLOW or strict pre-armed FIRE.
- Do not choose continuous DC reproduction versus pulse modulation, remove a baseline, or add recovery phases silently. Those choices change the experiment; see the open questions in `CONTINUOUS_MODE.md`.

## Evidence and continuation

- Keep source review, host-only checks, real Teensy compilation, bench measurements, and experiment validation separate. Never mark a feature tested solely from an earlier assistant's statement.
- Record exact source/library revisions, toolchain, flashed commit, load/wiring, commands, measurements, and failed/unperformed checks.
- Update the relevant notes after material work with actual behavior, unresolved questions, and the next actionable step. Preserve user decisions separately from implementation status.
