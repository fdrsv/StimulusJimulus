# Firmware history and reconciliation

Reconciled **2026-12-04** using local Git history, a successful fetch of `origin/main`, the immutable attachment, and the actual source files. No source was reverted or merged from an older numbered sketch.

## Lineage

| Revision / artifact | What it establishes |
| --- | --- |
| Original history through `1f57fd942de7f1a5c25a984efa0df60c9c616d61` | Nineteen original commits retained as ancestors, including the parametric pulser's history before the folder move |
| `ef3dcf06077290799bb14693d375f35bd1979f6d` | Pure rename to `ino/StimulusJimulus/StimulusJimulus.ino`; no firmware content changes |
| `reference/attachments/stimJimParametricPulser(20261023-000645).ino` | Immutable supplied v3 baseline; normalized text matches the pre-vNext renamed Git sketch, despite raw CRLF/LF differences |
| `a74b527035291cb1b83cdd54df41b08d8ae289cb` | Promotes reviewed vNext into the canonical regular sketch and tracks the library/docs/references |
| Commit containing this reconciliation | Adds the separate FOLLOW bench sketch, its production-core host tests, both mode guides, bench evidence and continuation handoff; regular firmware/library/reference bytes remain unchanged from the recorded vNext baseline |

On fetch, local HEAD and `origin/main` both pointed to `a74b527`, with no divergent commits. Push access was checked with a dry run before publication. Use Git rather than this prose to identify the final publication commit and any subsequent changes.

## Behavior relative to the supplied baseline

| Area | Supplied v3 / pre-vNext sketch | Current regular vNext | Separate FOLLOW bench |
| --- | --- | --- | --- |
| Waveforms | Square and Gaussian; trains | Adds explicit biphasic square phases | External input voltage reproduction; fixed HOLD |
| Definitions | Legacy DEF forms | Trimmed `DEF slot=... type=...`, legacy aliases retained, explicit waveform mode | Dedicated strict line/command parser; no slots |
| Train launch | First waveform waits for train scheduling | Direct first waveform launch; counted final completion improved | No train scheduler |
| DOUT | Old 200 ms minimum and global gate | Minimum clamp removed; slot force-on can override global off | Pin 15 optional callback pulses, default off |
| EEPROM | v3 | v4, but full image still 33 bytes over capacity | No EEPROM operations |
| External input | Digital trigger edges | Digital trigger edges; ISR preparation/printing remains | ADC0 on IN0, 20 kHz nominal, channel 0 voltage output |
| Shutdown/faults | Regular-engine limitations | Pending-confirmation STOP, ignored timer failures and shared ownership remain | STOP acknowledgment, per-run 30-second lease, ADC/timer/overrun fault latch |

This table compares source behavior, not measured timing, fidelity, or safe delivery. Detailed source findings are [SOURCE_AUDIT.md](SOURCE_AUDIT.md); current user documentation is [DISCRETE_MODE.md](DISCRETE_MODE.md) and [FOLLOW_BENCH.md](FOLLOW_BENCH.md).

## Exact identities and removed local variants

- Canonical regular vNext SHA-256: `a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114`.
- Pre-vNext renamed Git blob raw SHA-256: `86e991a5bd43921826a3bd2f112cdc0845a139c3790361680f9ac3e216842a49`.
- Immutable attachment raw SHA-256: `3d0188098caa859588102c8a7c6e644c27b3156e4178f0346279d83abb7b3064`.
- The old local stock/step1-step4/version-suffixed files were inventoried before the October consolidation; their names, sizes and hashes remain in the historical [source manifest](validation/2026-10-23/source-manifest.json). Step4 differed from the attachment only in comments/line endings according to that review.
- Their exact local recovery snapshot remains under ignored `.local-backups/`; it is not claimed to be present in a fresh clone. The original tracked firmware history and immutable supplied attachment are available from Git. Do not recreate numbered active sketches from filenames alone.

The current [release reconciliation record](validation/2026-12-04/reconciliation.json) fingerprints both targets, tests, dependencies and preserved material, and links the new build/test logs. Historical validation records remain unchanged as snapshots of their original checks.

## Inspect or compare versions

```text
git log --follow -- ino/StimulusJimulus/StimulusJimulus.ino
git show ef3dcf0:ino/StimulusJimulus/StimulusJimulus.ino
git diff ef3dcf0 a74b527 -- ino/StimulusJimulus/StimulusJimulus.ino
git log --oneline -- ino/StimulusJimulusFollowBench tests docs
```

Maintain two active sketch directories because they serve different purposes. Future revisions belong in commits on those paths. Installing one sketch replaces the other on a board; regular CLI commands and bench CLI commands are not interchangeable.
