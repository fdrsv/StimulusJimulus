# StimulusJimulus

Firmware for the original **Teensy 3.5 StimJim** hardware. Current repository reconciliation: **2026-12-04**.

## Choose one firmware target

| Target | Sketch | Guide | Current scope |
| --- | --- | --- | --- |
| Discrete vNext | [StimulusJimulus.ino](ino/StimulusJimulus/StimulusJimulus.ino) | [DISCRETE_MODE.md](docs/DISCRETE_MODE.md) | Square, Gaussian, biphasic square, trains, voltage/current modes, triggers, DOUT; known reliability defects remain |
| Continuous bench | [StimulusJimulusFollowBench.ino](ino/StimulusJimulusFollowBench/StimulusJimulusFollowBench.ino) | [FOLLOW_BENCH.md](docs/FOLLOW_BENCH.md) | Nominal 0-3.3 V IN0-to-OUT0 voltage following at 20 kHz; HOLD; STOP/fault latch; 30-second runs |

Open and compile one sketch directory at a time. Uploading one replaces the other on the board. They have different serial commands; FOLLOW is not implemented inside the regular engine. Keep stable sketch paths and use Git commits for revisions.

The continuous target is for bench loads, with no electrodes. Its loaded noise protocol uses a 5.1 kohm resistor and appropriate differential measurement. A separate, deliberately earth-referenced passive-probe/unloaded functional check is documented because that was the equipment available.

## Start and continue

- [START_HERE.md](START_HERE.md): compact orientation and reading map.
- [HANDOFF.md](docs/HANDOFF.md): source identities, user decisions, validation status and next steps.
- [LOCAL_CODEX_START.md](docs/LOCAL_CODEX_START.md): ready-to-paste opening task for a new chat.
- [FIRMWARE_HISTORY.md](docs/FIRMWARE_HISTORY.md): comparison with the earlier v3/step variants and preserved Git ancestry.
- [REMAINING_ISSUES.md](docs/REMAINING_ISSUES.md) and [SOURCE_AUDIT.md](docs/SOURCE_AUDIT.md): indexed open issues and source evidence.
- [BENCH_RESULTS.md](docs/BENCH_RESULTS.md): actual software checks, user-reported HOLD/shutdown results, and unperformed measurements.
- [BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md): explicit library/toolchain commands and retained logs.
- [CONTINUOUS_MODE.md](docs/CONTINUOUS_MODE.md): future experimental scaling, recovery and interface decisions.

## Evidence and limitations

Both targets compiled on 2026-12-04 with Arduino CLI 1.3.1, Teensy 1.60.0, Arm GNU 11.3.1, USB Serial, 120 MHz and Faster/-O2, using the explicit bundled library (metadata 0.17) and ADC 9.1 for FOLLOW. The FOLLOW host suite passed 24,790 checks against its actual production core/parser. See the [dated reconciliation record](docs/validation/2026-12-04/reconciliation.json).

The regular sketch and bundled hardware library retain their reviewed vNext bytes. Existing regular-engine defects include confirmation-blocked STOP, ISR preparation/printing, a **4129-byte EEPROM image versus 4096-byte capacity**, Gaussian/duration-train timing, partial validation and shared channel ownership. The bench engine's protections do not fix those defects.

The user reported uploading the bench sketch, seeing HOLD work, and shutdown checks passing. No exact flashed binary identity, numerical noise/latency results or FOLLOW captures were supplied. Compilation, host simulation, physical bench evidence and experiment acceptance remain separate. Neither target's build logs establish biological suitability.

## Repository and preserved references

Repository: [fdrsv/StimulusJimulus](https://github.com/fdrsv/StimulusJimulus). The original history remains in Git, including the pure sketch rename `ef3dcf0` and vNext promotion `a74b527`.

```text
git log --follow -- ino/StimulusJimulus/StimulusJimulus.ino
```

[stimjim/](stimjim/library.properties) is the explicit bundled hardware dependency. [Reference attachments](reference/SHA256SUMS.txt) and the [historical CLI cheatsheet](reference/stimjim_cheatsheet_extended3.pdf) are immutable provenance, not current command documentation. Previous local stock/step/version folders were consolidated after fingerprinting; ignored `.local-backups/` recovery snapshots and generated `.build/` outputs are not part of a clone. Unrelated audio/PDF exercise files are outside this firmware publication.
