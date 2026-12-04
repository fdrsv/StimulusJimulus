/*
  StimulusJimulus analog-follow BENCH ONLY, original Teensy 3.5 StimJim.
  IN0 (22/A8) -> channel 0, nominal 0..3.3 V, 20 kHz, 30-second runs.
  Resistor dummy load + differential probe only. No biological validation.
  This is a separate-purpose bench sketch, not a revision of the regular sketch.
*/
#include <Stimjim.h>
#include <ADC.h>
#include <IntervalTimer.h>
#include "FollowBenchCore.h"

#if !defined(__MK64FX512__)
#error "StimulusJimulusFollowBench requires the original Teensy 3.5 target"
#endif
static_assert(IN0 == 22 && IN1 == 23, "Review the installed hardware-library pin mapping");
static_assert(F_CPU % 1000000 == 0, "Cycle timing requires an integer MHz CPU clock");

static const uint8_t TIMING_PIN = 15;
static void sample_tick_isr();
static void run_timeout_isr();

class BenchHardware {
 public:
  void begin() {
    // Assert grounding controls before the library initializes SPI and calibrates.
    const uint8_t controls[] = {OE0_0, OE1_0, OE0_1, OE1_1};
    for (uint8_t pin : controls) { pinMode(pin, OUTPUT); digitalWriteFast(pin, HIGH); }
    pinMode(TIMING_PIN, OUTPUT);
    timingPin(false);
    Stimjim.begin(); // Includes grounded ADC/current calibration, not voltage sweep.
    Stimjim.voltageOffsets[0] = Stimjim.voltageOffsets[1] = 0;
    groundOutputs();
    pinMode(LED0, OUTPUT);
    pinMode(LED1, OUTPUT);
    led(false);
    pinMode(IN0, INPUT_DISABLE);
    pinMode(IN1, INPUT_DISABLE);
    detachInterrupt(IN0);
    detachInterrupt(IN1);

    // Drain constructor calibration before changing configuration. No calibration
    // or ADC configuration is performed by the firing callbacks.
    adc_.adc0->wait_for_cal();
    adc_.adc1->wait_for_cal();
    adc_.adc0->setReference(ADC_REFERENCE::REF_3V3);
    adc_.adc0->setResolution(12);
    adc_.adc0->setAveraging(0);
    adc_.adc0->setConversionSpeed(ADC_CONVERSION_SPEED::MED_SPEED);
    adc_.adc0->setSamplingSpeed(ADC_SAMPLING_SPEED::MED_SPEED);
    adc_.adc0->wait_for_cal();
    adc_.adc0->disableInterrupts();
    adc_.adc1->disableInterrupts();
    adc_.adc0->stopContinuous();
    adc_.adc1->stopContinuous();
    configured_ = adc_.adc0->checkPin(IN0)
      && adc_.adc0->fail_flag == ADC_ERROR::CLEAR
      && adc_.adc0->getResolution() == 12
      && adc_.adc0->getMaxValue() == FollowBench::ADC_MAX;
    sampleTimer_.priority(64);
    runTimer_.priority(64); // Same priority: timeout cannot nest inside a DAC write.
    ARM_DEMCR |= ARM_DEMCR_TRCENA;
    ARM_DWT_CTRL |= ARM_DWT_CTRL_CYCCNTENA;
  }
  bool configured() const { return configured_; }
  uint32_t lock() {
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r" (mask) :: "memory");
    return mask;
  }
  void unlock(uint32_t mask) { __asm__ volatile("msr primask, %0" :: "r" (mask) : "memory"); }
  uint32_t cycles() const { return ARM_DWT_CYCCNT; }
  uint32_t cyclesPerUs() const { return F_CPU / 1000000; }
  uint32_t microsNow() const {
    // Elapsed reporting needs only milliseconds. This core's micros() enables
    // IRQs unconditionally; millis() is an atomic read and preserves our guard.
    // Deadlines use IntervalTimer, and callback timing uses DWT, not this clock.
    return millis() * 1000u;
  }
  bool startAdc() {
    // Never take ADC_Module's save/restore-in-use path or calibration wait here.
    return configured_ && adc_.adc0->fail_flag == ADC_ERROR::CLEAR
      && !adc_.adc0->isConverting() && adc_.adc0->startSingleRead(IN0);
  }
  bool adcComplete() { return adc_.adc0->isComplete(); }
  int32_t readAdc() { return adc_.adc0->readSingle(); }
  void stopAdc() { adc_.adc0->stopContinuous(); }
  bool startSampleTimer() { return sampleTimer_.begin(sample_tick_isr, FollowBench::SAMPLE_US); }
  bool startRunTimer() { return runTimer_.begin(run_timeout_isr, FollowBench::RUN_US); }
  void stopSampleTimer() { sampleTimer_.end(); }
  void stopRunTimer() { runTimer_.end(); }
  void writeDac(int16_t code) { Stimjim.writeToDac(0, code); }
  void enableOutput() { Stimjim.setOutputMode(0, 0); }
  void groundOutputs() {
    Stimjim.setOutputMode(0, 3);
    Stimjim.setOutputMode(1, 3);
    Stimjim.writeToDacs(0, 0);
  }
  void timingPin(bool high) { digitalWriteFast(TIMING_PIN, high ? HIGH : LOW); }
  void led(bool on) {
    digitalWriteFast(LED0, on ? HIGH : LOW);
    digitalWriteFast(LED1, LOW);
  }
 private:
  ADC adc_;
  IntervalTimer sampleTimer_;
  IntervalTimer runTimer_;
  bool configured_ = false;
};

static BenchHardware hardware;
static FollowBench::Engine<BenchHardware> engine(hardware);
static FollowBench::LineReader receiver;

static void sample_tick_isr() { engine.onSampleTick(); }
static void run_timeout_isr() { engine.onRunTimeout(); }

static void print_help() {
  Serial.println("StimulusJimulus FOLLOW BENCH ONLY: resistor load; NO ELECTRODES");
  Serial.println("IN0=22/A8 -> CH0 voltage; CH1 grounded; 20000Hz; nominal 0..3.3V 1:1");
  Serial.println("12-bit ADC, no averaging/filtering; ADC reference nominal 3.3V; DAC step ~0.4574mV");
  Serial.println("FOLLOW                  start sampled following; first output after first valid tick");
  Serial.println("HOLD voltage=1.65V       constant DAC output, sampler stopped; units V or mV; 0..3.3V");
  Serial.println("STOP                    ground outputs; acknowledge fault; last_fault retained");
  Serial.println("STATUS                  state, samples, rails, callback timing, last fault");
  Serial.println("TIMING ON|OFF           pin15 callback pulses; default OFF; disable for quiet-noise tests");
  Serial.println("HELP                    commands; one per LF-terminated line; commands uppercase");
  Serial.println("Every FOLLOW/HOLD expires after 30s. Active runs reject restart; STOP first.");
  Serial.println("No EEPROM, edge triggers, charge recovery, source heartbeat, or automatic restart.");
  Serial.println("Rail samples do not distinguish legitimate endpoints from overrange; verify NI voltage first.");
  Serial.println("Timeout/overrun checks cannot stop a hung CPU/SPI peripheral. No hardware validation claimed.");
}

static void print_status() {
  const FollowBench::Snapshot s = engine.snapshot(); // IRQ mask ends before printing.
  Serial.print("OK STATUS state="); Serial.print(FollowBench::stateName(s.state));
  Serial.print(" output_enabled="); Serial.print(s.outputEnabled ? 1 : 0);
  Serial.print(" last_fault="); Serial.print(FollowBench::faultName(s.lastFault));
  Serial.print(" last_stop_reason="); Serial.print(FollowBench::stopName(s.stopReason));
  Serial.print(" elapsed_ms="); Serial.print(s.elapsedUs / 1000);
  Serial.print(" samples="); Serial.print(s.stats.samples);
  Serial.print(" callbacks="); Serial.print(s.stats.callbacks);
  Serial.print(" adc_min=");
  if (s.stats.samples) Serial.print(s.stats.adcMin); else Serial.print("NA");
  Serial.print(" adc_max=");
  if (s.stats.samples) Serial.print(s.stats.adcMax); else Serial.print("NA");
  Serial.print(" rail_low="); Serial.print(s.stats.railLow);
  Serial.print(" rail_high="); Serial.print(s.stats.railHigh);
  Serial.print(" adc_misses="); Serial.print(s.stats.adcMisses);
  Serial.print(" adc_start_failures="); Serial.print(s.stats.adcStartFailures);
  Serial.print(" timer_failures="); Serial.print(s.stats.timerFailures);
  Serial.print(" overruns="); Serial.print(s.stats.overruns);
  Serial.print(" max_callback_us=");
  Serial.print(static_cast<double>(s.stats.maxCallbackCycles) / hardware.cyclesPerUs(), 3);
  Serial.print(" max_tick_gap_us=");
  Serial.print(static_cast<double>(s.stats.maxTickGapCycles) / hardware.cyclesPerUs(), 3);
  Serial.print(" timing="); Serial.print(s.timing ? "ON" : "OFF");
  Serial.print(" last_applied_dac="); Serial.println(s.lastDac);
}

void setup() {
  Serial.begin(256000);
  hardware.begin();
  engine.initialize(MILLIVOLTS_PER_DAC);
  print_help();
  print_status();
}

void loop() {
  // Limit work per pass. Timer cleanup does not depend on serial progress.
  for (unsigned n = 0; n < 64 && Serial.available() > 0; ++n) {
    const FollowBench::LineReader::Result result = receiver.feed(static_cast<char>(Serial.read()));
    if (result == FollowBench::LineReader::Result::NONE) continue;
    if (result == FollowBench::LineReader::Result::OVERFLOW) {
      Serial.println("ERR LINE code=INVALID msg=overlong_or_control_character_line_discarded");
      continue;
    }
    if (!receiver.line()[0]) continue;
    const FollowBench::Command command = FollowBench::parseCommand(receiver.line());
    const FollowBench::Reply reply = engine.execute(command);
    if (reply == FollowBench::Reply::INVALID) Serial.println("ERR COMMAND code=BAD_ARG use_HELP");
    else if (reply == FollowBench::Reply::BUSY) Serial.println("ERR COMMAND code=BUSY STOP_first");
    else if (reply == FollowBench::Reply::NEED_STOP) Serial.println("ERR COMMAND code=FAULT_LATCHED STOP_to_acknowledge");
    else if (reply == FollowBench::Reply::FAULTED) { Serial.println("ERR COMMAND code=FAULT"); print_status(); }
    else if (command.kind == FollowBench::Kind::HELP) print_help();
    else if (command.kind == FollowBench::Kind::STATUS) print_status();
    else {
      Serial.print("OK "); Serial.println(receiver.line());
    }
  }
}
