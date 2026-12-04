# Bench results and evidence boundaries

Reconciled **2026-12-04** from project source, retained software logs and the user's earlier chat reports. Exact physical test dates and a flashed source/binary hash were not independently recorded. The dated October record directory identifies the retained notes; it is not proof of a measured event timestamp.

## Result register

| Item | Evidence | Status / limits |
| --- | --- | --- |
| Regular vNext target build | Real Teensy CLI/compiler logs, October and current publication checks | Software compilation; no measured waveform/timing acceptance |
| EEPROM capacity | Actual Arm-target ABI assertions: image 4129 bytes, capacity 4096 | Confirmed source/layout defect, 33 bytes excess; no SAVE/LOAD acceptance |
| FOLLOW host suite | Production core/parser exercised with deterministic fake hardware; dated logs | Mapping, commands, state and injected-failure simulation; no peripheral measurement |
| FOLLOW target build | Real Teensy 3.5 compilation with bundled driver and ADC 9.1 | Software compilation; does not prove 20 kHz peripheral operation |
| Bench upload | User said SJ was connected by USB and bench firmware uploaded | User report; exact flashed commit/options/hash unknown |
| Initial HOLD | Pasted CLI transcript: HOLD 1.65 V accepted, state HOLD, output_enabled=1, DAC=3607, elapsed=6685 ms, no fault | Software command-path evidence only; no analog readback |
| Initial absent scope display | User reported no change, then reported "works!" after troubleshooting advice | Resolved by user report; actual cause and numerical voltage were not supplied |
| STOP and 30-second shutdown | User said "shutdown passed as well" after the two checks were requested | Qualitative user-reported pass; no waveform, exact delay, or post-timeout STATUS supplied |
| NI triangle FOLLOW | User requested test; connection and generation instructions supplied | No resulting FOLLOW STATUS, input/output capture or pass report supplied |
| Noise / transfer / latency / loaded response | Measurement procedure documented | No numeric results or captures supplied; thresholds not chosen |
| Historical discrete TTL use | Earlier reports of 3.3 V triggering with proper grounding and a Keysight source | Historical observation; not acceptance of current discrete engine's latency, charge, or A1-A9 |
| Electrode/biological use | None in this bench task | Not validated; no electrode settings or recovery policy inferred |

Raw supplied serial text and the progression of user reports are retained in [bench-session.json](validation/2026-10-23/follow-bench/bench-session.json). Its command fields are not physical output measurements. In HOLD, samples/callbacks=0 is expected because input sampling is stopped. Code 3607 corresponds nominally to 1.6498418 V; the physical voltage was not quantified.

## Equipment and wiring actually identified

- StimJim project target: original Teensy 3.5, using bundled library metadata 0.17. Physical PCB revision remains unverified.
- Scope: **Keysight DSOX1204G**. Only passive probes were available; probe model/attenuation and actual scope settings were not retained.
- NI: **LabVIEW**, reported 20 kHz system clock, **BNC-2110 physical AO1**. The connector block is not the DAQ device; underlying model, AO sample clock and channel mapping remain unknown.
- Initial output tests were allowed without an external resistor. Actual resistor presence was not confirmed, so do not label them 5 kohm loaded tests.
- The proposed passive setup places the tip on OUT0 center and clip on that same output's shell/return. This intentionally earth-references the output return through the scope. It is distinct from an isolation-preserving differential measurement. With two passive probes, both clips share scope earth and can join NI/input and output return domains.
- Electrode disconnection and specified probe attachment were instructions, not independent observations of the physical bench.

The approved loaded protocol uses approximately 5.1 kohm across OUT0 and a suitable differential probe. The later passive/unloaded check was a limited functional check. Keep those configurations separate when comparing noise or claiming relevance to a stimulation load.

## Next capture to request

1. Identify the actual NI device and physical channel driving the BNC-2110 AO1 jack. Record actual AO timing, not only the acquisition clock.
2. Verify a 10 Hz triangle on the scope before connecting SJ. The suggested first trial is 0.2-3.0 V (1.6 V offset, 1.4 V peak amplitude), leaving headroom inside the nominal 0-3.3 V input range. This was a suggested test setting, not a reported measurement or changed firmware scale.
3. Follow [FOLLOW_BENCH.md](FOLLOW_BENCH.md): IN0 to OUT0, TIMING OFF, FOLLOW, full STATUS after several seconds and after the 30-second timeout. Retain failures before restarting. Record grounding and whether the resistor is fitted.
4. Save scope PNG plus CSV from the same acquisition, with channel scale/offset, attenuation, DC coupling, bandwidth, sample rate, acquisition mode and timebase. A display screenshot alone cannot establish RMS noise or charge delivery.
5. Repeat the baseline/HOLD/FOLLOW comparisons with the stated dummy load and appropriate floating measurement arrangement. Separate ramp staircase, enable/reset/stop transients and random noise. Choose quantitative acceptance limits only after the measurement bandwidth and instrument floor are known.

No acquisition, upload or physical measurement is performed by the December repository publication. It adds evidence records and reproducible software checks. The current [validation manifest](validation/2026-12-04/reconciliation.json) identifies source hashes and toolchain; the device's flashed identity must be recorded separately at the next bench session.
