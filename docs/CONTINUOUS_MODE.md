# NI-DAQ continuous command mode: design brief

Reconciled on **2026-10-23** against the current development sketch and bundled `stimjim/` library; see [SOURCE_AUDIT.md](SOURCE_AUDIT.md). The newer finite-pulse features do not implement continuous following. The experiment choices below remain unresolved.

## User intent

The user wants SJ between an NI-DAQ-based closed-loop system and brain-stimulating electrodes. The NI output is a continuously varying voltage: a low baseline with occasional high excursions after feature detection. A digital representation may be available instead. This is not simply another binary trigger selecting a preset waveform.

The user specifically asked whether SJ can accept analog input and asked for gaps in understanding to be communicated clearly. Do not substitute a different waveform or imply that feasibility is already validated.

## What is known and what remains conditional

| Question | Current answer |
| --- | --- |
| How are BNC inputs used now? | Digital rising/falling-edge triggers. That matches the user's existing TTL use. Pulse voltage does not set stimulation strength. |
| Could the same connectors support analog measurement? | The original Teensy 3.5 schematic investigated in the chat connects them directly to pins 22/A8 and 23/A9, which support ADC input. The bundled `Stimjim.h:46-47` now confirms IN0=22 and IN1=23; physical board connectivity and analog electrical limits still need verification. |
| Does the current development firmware implement it? | No: no external-input ADC sampling or continuous-follow engine exists. Reconfiguration/new execution logic is needed. |
| Are the output-monitor ADCs usable external command inputs? | The bundled `Stimjim.h:81-83` and `Stimjim.cpp` identify these as output-voltage and current-sense monitors through the external ADC. Their bipolar ranges do not establish a bipolar external-BNC input range. |
| What voltage range can be assumed? | PJRC documents a default 0-3.3 V analog measurement range. Digital 5 V tolerance is not a 0-5 V measurement range. Negative or higher command voltages need an appropriate verified conditioning/protection design. |
| Does two-channel following already exist? | No. The current global runtime also prevents independent finite protocols. |

Rear GPIO includes additional microcontroller pins, but actual availability and mux/ADC/timer functions must be checked against the old Teensy board schematic, DOUT reservation, and future two-channel needs. Do not use newer StimJim controller schematics interchangeably.

## The main experiment decision

Two possible meanings of making the signal be seen by the brain:

1. **Reproduce the continuous electrical waveform.** For current mode, a candidate mapping is `Iout(t) = K * (Vcommand(t) - Vzero)`, with explicit gain, zero, polarity, and limits. A positive baseline may mean persistent one-polarity current and accumulated charge.
2. **Encode the signal in a biphasic pulse train.** The command controls pulse amplitude or rate while the SJ generates the individual phases. This may preserve a changing envelope but is a different electrical stimulus.

The user has not chosen between these. Do not silently high-pass, subtract baseline, add recovery phases, or assume that pulse modulation is scientifically interchangeable. Electrode material/area, load, delivered current charge, polarization, and exposure duration affect the design. Biphasic commands or nominal balance alone do not establish safe delivery. No electrode-specific limits have been supplied.

## Candidate integrations

### Analog command route

NI analog output -> range conditioning/protection if needed -> SJ input ADC -> fixed-rate calibrated mapping -> isolated SJ output -> stimulating electrode and isolated return.

This would be sampled following, not a direct analog pass-through. Select sample rate, input filtering, resolution, and output updates from the shortest meaningful excursion and required low-level fidelity. Added latency includes sampling phase, conversion, processing, DAC transfer/settling, and any filtering. No fixed rate or submillisecond claim is established.

Connect the NI reference to the SJ control/input reference as appropriate for the verified interface. Preserve the isolated stimulation-output domain; grounding its electrode return through NI or a grounded scope can defeat isolation. Use a suitable dummy load and measurement arrangement for initial testing.

### Digital sample route

NI emits encoded amplitude samples with explicit timing/framing -> suitable SJ pins/interface -> bounded receive buffer -> fixed-rate output engine.

Ordinary TTL edges do not convey arbitrary amplitudes. Possible formats need evaluation against the specific NI model: hardware-timed digital outputs/counters, available pin count, electrical levels, timing, sample encoding, synchronization, error detection, and underrun behavior. Do not assume the NI device exposes SPI or UART. Avoid individual human-readable CLI commands as the real-time sample transport.

## Firmware design expectations, still proposals

- Provisional label FOLLOW; no command syntax has been approved or implemented. Existing BIPHASIC_SQUARE/train definitions are finite preset stimuli, not command-input modulation. Global state and live-edit/cache defects remain; do not infer a following engine from those pulse features.
- Keep configuration/arming separate from execution. Use bounded callbacks or DMA where justified by the measured budget; no parsing/printing/table generation in the sampling/output path.
- Define input/output zero, scale, polarity, calibrated range, resolution, sample timing, clipping/rejection, and stop/fault behavior explicitly.
- Respect per-channel ownership and the eventual independent-experiment requirement. Do not reuse global grounding as normal channel-local cleanup.
- Define how command, marker, and actual-output evidence are recorded; marker timing is not a direct current measurement.
- Provide independently monitored enable/heartbeat or equivalent source-validity information. A constant analog voltage cannot distinguish a valid steady command from a frozen controller. A watchdog implemented on a hung CPU cannot by itself guarantee hardware output shutdown.
- For digital input, detect missing/invalid samples and underrun rather than holding the last possibly high command indefinitely.

## Questions to resolve with the user

1. Exact NI model, software, output port(s), timing mode, and potential digital encoding.
2. Command min/max voltage, zero/baseline, sign, waveform sample rate/bandwidth, shortest spike, and typical session duration.
3. Literal continuous waveform reproduction or pulse modulation; current versus voltage output; required low-level and peak range/resolution.
4. Acceptable latency/jitter and which distortions/filtering are scientifically acceptable.
5. Preparation, electrode material/area, load/impedance, return arrangement, and already established charge/polarization limits.
6. One or two concurrent streams, and available pins for source-validity and recording markers.

Until these are answered, prepare architecture and bench measurements without inventing gain, output amplitudes, sample rates, or a physiological protocol.

## References from the earlier investigation

- [PJRC Teensy 3.5 documentation](https://www.pjrc.com/store/teensy35.html)
- [Teensy 3.5 pinout](https://www.pjrc.com/teensy/card8a_rev3_web.pdf)
- [Original Teensy-based StimJim schematic](https://github.com/open-ephys/stimjim/blob/eea7f619a7548ba40b5d9341e9c90e2af8f7c410/schematic.pdf)
- [NI example: hardware-timed versus software-timed digital generation](https://www.ni.com/docs/en-US/bundle/pxie-6368/page/dig-waveform-gen-methods.html) - not confirmation of the user's hardware capabilities.
- [Research on direct-current stimulation interfaces](https://pmc.ncbi.nlm.nih.gov/articles/PMC4050981/) - background, not a validated protocol for this apparatus.

These links carry prior research context. The 2026-10-23 reconciliation inspected local firmware/library/core files and performed compile/layout checks; it did not revalidate these external references or the physical hardware. No gain, output waveform interpretation, conditioning design, or sample rate was selected.
