# NI-DAQ continuous command mode: design brief

Reconciled on **2026-12-04**, preserving the 2026-10-23 source review; see [SOURCE_AUDIT.md](SOURCE_AUDIT.md). The regular finite-pulse firmware does not implement continuous following. A separate bench target is implemented; experiment-ready following remains unvalidated. Current commissioning evidence is in [BENCH_RESULTS.md](BENCH_RESULTS.md).

## User intent

The user wants SJ between an NI-DAQ-based closed-loop system and brain-stimulating electrodes. The NI output is a continuously varying voltage: a low baseline with occasional high excursions after feature detection. A digital representation may be available instead. This is not simply another binary trigger selecting a preset waveform.

The user specifically asked whether SJ can accept analog input and asked for gaps in understanding to be communicated clearly. Do not substitute a different waveform or imply that feasibility is already validated.

## User decisions and immediate bench scope (2026-10-23)

- Sampled **voltage** reproduction was selected. The later experimental waveform is the square of a raw/downsampled real-time recording in microvolts from another brain region. Squaring gives squared units: its conversion to electrode voltage still needs an explicit gain/normalization. Raw-square, square-after-downsampling, and a smoothed power envelope are not interchangeable choices.
- NI is programmed in LabVIEW; the reported system clock is 20 kHz and meaningful excursions are about 2 ms. The exact NI model, actual AO timing, and experimental signal/output scale remain unknown.
- Approximate electrode impedance is 5 kOhm. Material, exposed area, measurement frequency, complete electrode/return impedance, and session duration remain unknown. A single impedance value does not establish delivered current or charge.
- Charge recovery is deferred to later work. Whether interruptions are acceptable, their ownership, polarity/limits, timing, and treatment of incoming features are not decided; no recovery was authorized for the bench prototype.
- Immediate implementation: dedicated bench firmware, NI 0-3.3 V sawtooth mapped nominally 1:1 to SJ voltage, channel 0 only, 20 kHz, approximately 5.1 kOhm dummy resistor, differential/isolated probe, 30-second FOLLOW/HOLD runs. No electrodes. See [FOLLOW_BENCH.md](FOLLOW_BENCH.md). Source/host checks/target compilation do not establish hardware feasibility/noise acceptance.

Subsequent bench reports identify a Keysight DSOX1204G, passive probes only, and BNC-2110 physical AO1. The BNC-2110 is the connector block, not the DAQ device. Working HOLD and shutdown were user-reported after an initial display issue; no numeric captures or FOLLOW results were supplied. A deliberately grounded, initially unloaded passive-probe functional check was allowed, separate from the loaded/floating noise protocol. The requested next source is a triangle; the suggested first trial is 10 Hz, 0.2-3.0 V for rail headroom, followed by endpoint characterization. The firmware's nominal mapping remains 0-3.3 V.

## What is known and what remains conditional

| Question | Current answer |
| --- | --- |
| How are BNC inputs used now? | Digital rising/falling-edge triggers. That matches the user's existing TTL use. Pulse voltage does not set stimulation strength. |
| Could the same connectors support analog measurement? | The original Teensy 3.5 schematic investigated in the chat connects them directly to pins 22/A8 and 23/A9, which support ADC input. The bundled `Stimjim.h:46-47` now confirms IN0=22 and IN1=23; physical board connectivity and analog electrical limits still need verification. |
| Does firmware implement it? | Regular sketch: no. Dedicated FOLLOW bench sketch: nominal 0-3.3 V, single-channel 20 kHz voltage reproduction only, with strict commands and bounded runs; hardware tests pending. |
| Are the output-monitor ADCs usable external command inputs? | The bundled `Stimjim.h:81-83` and `Stimjim.cpp` identify these as output-voltage and current-sense monitors through the external ADC. Their bipolar ranges do not establish a bipolar external-BNC input range. |
| What voltage range can be assumed? | PJRC documents a default 0-3.3 V analog measurement range. Digital 5 V tolerance is not a 0-5 V measurement range. Negative or higher command voltages need an appropriate verified conditioning/protection design. |
| Does two-channel following already exist? | No. The current global runtime also prevents independent finite protocols. |

Rear GPIO includes additional microcontroller pins, but actual availability and mux/ADC/timer functions must be checked against the old Teensy board schematic, DOUT reservation, and future two-channel needs. Do not use newer StimJim controller schematics interchangeably.

## Selected experiment direction and unresolved scaling

The user chose literal sampled voltage reproduction rather than encoding the signal in a biphasic pulse train. The bench prototype preserves the NI command without squaring or subtracting baseline. A later experiment would need an explicit definition such as `Vout(t) = Vscale * (x(t) / xreference)^2`, including preprocessing, units, polarity, gain, limits, bandwidth, and baseline treatment. No numerical electrode settings have been selected.

Do not silently high-pass, subtract baseline, add recovery phases, or substitute pulse modulation. Recovery choices, execution, and scheduling remain undecided. Actual current/charge and electrode polarization require characterization. Biphasic commands or nominal balance alone do not establish safe delivery.

## Candidate integrations

### Analog command route

NI analog output -> range conditioning/protection if needed -> SJ input ADC -> fixed-rate calibrated mapping -> isolated SJ output -> stimulating electrode and isolated return.

The bench target implements sampled following at a nominal 20 kHz using a previous-conversion pipeline, not a direct analog pass-through. For later experimental fidelity, choose input conditioning/filtering and verify the actual update rate, reference accuracy and bandwidth against the shortest meaningful excursion. Added latency includes sampling phase, conversion, processing, DAC transfer/settling, and any filtering. No measured submillisecond latency claim is established.

Connect the NI reference to the SJ control/input reference as appropriate for the verified interface. Preserve the isolated stimulation-output domain; grounding its electrode return through NI or a grounded scope can defeat isolation. Use a suitable dummy load and measurement arrangement for initial testing.

### Digital sample route

NI emits encoded amplitude samples with explicit timing/framing -> suitable SJ pins/interface -> bounded receive buffer -> fixed-rate output engine.

Ordinary TTL edges do not convey arbitrary amplitudes. Possible formats need evaluation against the specific NI model: hardware-timed digital outputs/counters, available pin count, electrical levels, timing, sample encoding, synchronization, error detection, and underrun behavior. Do not assume the NI device exposes SPI or UART. Avoid individual human-readable CLI commands as the real-time sample transport.

## Firmware design expectations, still proposals

- FOLLOW is now the command in the separate resistor-only bench target. It is not a command in the regular sketch, and the experiment-ready interface is not finalized. Existing BIPHASIC_SQUARE/train definitions remain finite preset stimuli. Global state and live-edit/cache defects remain in the regular sketch.
- Keep configuration/arming separate from execution. Use bounded callbacks or DMA where justified by the measured budget; no parsing/printing/table generation in the sampling/output path.
- Define input/output zero, scale, polarity, calibrated range, resolution, sample timing, clipping/rejection, and stop/fault behavior explicitly.
- Respect per-channel ownership and the eventual independent-experiment requirement. Do not reuse global grounding as normal channel-local cleanup.
- Define how command, marker, and actual-output evidence are recorded; marker timing is not a direct current measurement.
- Provide independently monitored enable/heartbeat or equivalent source-validity information. A constant analog voltage cannot distinguish a valid steady command from a frozen controller. A watchdog implemented on a hung CPU cannot by itself guarantee hardware output shutdown.
- For digital input, detect missing/invalid samples and underrun rather than holding the last possibly high command indefinitely.

## Questions to resolve with the user

1. Actual NI DAQ model, AO timing and physical-channel mapping behind BNC-2110 AO1. LabVIEW and the reported 20 kHz system clock are already known; do not treat them as proof of AO timing.
2. Experimental command/output scale, baseline/polarity, bandwidth and session duration. Bench range is already nominally 0-3.3 V and reported meaningful excursions are about 2 ms.
3. Explicit gain/normalization and preprocessing for the selected squared-recording voltage reproduction; required baseline/peak range and resolution.
4. Acceptable latency/jitter and which distortions/filtering are scientifically acceptable.
5. Preparation, electrode material/area, load/impedance, return arrangement, and already established charge/polarization limits.
6. One or two concurrent streams, and available pins for source-validity and recording markers.

These questions constrain later experimental operation. They do not undo the already selected bench range/rate or block documenting the existing bench implementation. Do not invent an experimental gain, recovery waveform, or physiological protocol.

## References from the earlier investigation

- [PJRC Teensy 3.5 documentation](https://www.pjrc.com/store/teensy35.html)
- [Teensy 3.5 pinout](https://www.pjrc.com/teensy/card8a_rev3_web.pdf)
- [Original Teensy-based StimJim schematic](https://github.com/open-ephys/stimjim/blob/eea7f619a7548ba40b5d9341e9c90e2af8f7c410/schematic.pdf)
- [NI example: hardware-timed versus software-timed digital generation](https://www.ni.com/docs/en-US/bundle/pxie-6368/page/dig-waveform-gen-methods.html) - not confirmation of the user's hardware capabilities.
- [Research on direct-current stimulation interfaces](https://pmc.ncbi.nlm.nih.gov/articles/PMC4050981/) - background, not a validated protocol for this apparatus.

These links carry prior research context, not a validated electrode protocol. The October source/compile/layout review and December software rechecks are distinct from physical validation. Sampled voltage reproduction and the bench rate/range are selected; experimental normalization, conditioning, recovery and electrode parameters remain undecided.
