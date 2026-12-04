#include "FollowBenchCore.h"
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace FollowBench;
static unsigned checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) throw std::runtime_error( \
  std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #condition); } while (0)

struct FakeHardware {
  bool setupOk = true, locked = false, output = false, ledOn = false, timing = false;
  bool sampleTimer = false, runTimer = false, sampleTimerOk = true, runTimerOk = true;
  bool complete = false, converting = false;
  unsigned startCount = 0, failStartAt = 0, writes = 0;
  uint32_t now = 0, cycle = 0, writeCycles = 20;
  int32_t raw = 0;
  int16_t dac = 0;
  std::vector<std::string> events;
  bool configured() const { return setupOk; }
  uint32_t lock() { const uint32_t previous = locked; locked = true; return previous; }
  void unlock(uint32_t previous) { locked = previous; }
  uint32_t cycles() const { return cycle; }
  uint32_t cyclesPerUs() const { return 120; }
  uint32_t microsNow() const { return now; }
  bool startAdc() {
    ++startCount;
    if (failStartAt == startCount) return false;
    CHECK(!converting);
    complete = false; converting = true; return true;
  }
  bool adcComplete() { return complete; }
  int32_t readAdc() { CHECK(complete); complete = false; return raw; }
  void stopAdc() { converting = complete = false; }
  bool startSampleTimer() { sampleTimer = sampleTimerOk; return sampleTimerOk; }
  bool startRunTimer() { runTimer = runTimerOk; return runTimerOk; }
  void stopSampleTimer() { sampleTimer = false; }
  void stopRunTimer() { runTimer = false; }
  void writeDac(int16_t value) { dac = value; ++writes; cycle += writeCycles; events.push_back("write"); }
  void enableOutput() { output = true; events.push_back("enable"); }
  void groundOutputs() { output = false; dac = 0; events.push_back("ground"); }
  void timingPin(bool high) { timing = high; }
  void led(bool on) { ledOn = on; }
  void finishAdc(int32_t value) { CHECK(converting); raw = value; converting = false; complete = true; }
};

struct Fixture {
  FakeHardware hw;
  Engine<FakeHardware> engine;
  Fixture() : engine(hw) { CHECK(engine.initialize(0.4574)); }
  Reply command(const char* line) { return engine.execute(parseCommand(line)); }
  void tick(int32_t raw) {
    hw.now += SAMPLE_US; hw.cycle += SAMPLE_US * hw.cyclesPerUs();
    hw.finishAdc(raw); engine.onSampleTick();
  }
  void stopped(State expected) {
    CHECK(engine.snapshot().state == expected);
    CHECK(!hw.output && !hw.ledOn && !hw.timing);
    CHECK(!hw.sampleTimer && !hw.runTimer && !hw.converting);
  }
};

static void mappingAndPipeline() {
  Fixture f;
  f.stopped(State::IDLE);
  CHECK(f.command("FOLLOW") == Reply::OK);
  CHECK(!f.hw.output && f.hw.sampleTimer && f.hw.runTimer);
  CHECK(!f.engine.snapshot().outputEnabled);
  int previous = -1;
  for (int raw = 0; raw <= ADC_MAX; ++raw) {
    f.tick(raw);
    CHECK(f.hw.output && f.hw.ledOn);
    CHECK(f.hw.dac >= previous && f.hw.dac >= 0 && f.hw.dac <= 7215);
    CHECK(abs(f.hw.dac - static_cast<int>(lround(raw * 7215.0 / ADC_MAX))) == 0);
    previous = f.hw.dac;
  }
  const Snapshot s = f.engine.snapshot();
  CHECK(s.stats.samples == 4096 && s.stats.callbacks == 4096);
  CHECK(s.stats.adcMin == 0 && s.stats.adcMax == ADC_MAX);
  CHECK(s.stats.railLow == 1 && s.stats.railHigh == 1);
  CHECK(s.stats.adcMisses == 0 && s.stats.overruns == 0);
  CHECK(previous == 7215);
  // Output mode is not enabled until after writing the first valid sample.
  const auto firstEnable = std::find(f.hw.events.begin(), f.hw.events.end(), "enable");
  CHECK(firstEnable != f.hw.events.begin() && *(firstEnable - 1) == "write");
  CHECK(f.command("FOLLOW") == Reply::BUSY);
  CHECK(f.command("HOLD voltage=1V") == Reply::BUSY);
  CHECK(f.command("STOP") == Reply::OK);
  const unsigned writes = f.hw.writes;
  f.engine.onSampleTick(); f.engine.onRunTimeout();
  CHECK(f.hw.writes == writes); // Pending callbacks cannot re-enable output.
  f.stopped(State::IDLE);
  CHECK(f.engine.snapshot().stopReason == StopReason::COMMAND);
}

static void commandsAndLines() {
  const char* valid[] = {"FOLLOW", " STOP \t", "HELP", "STATUS", "TIMING ON", "TIMING OFF",
    "HOLD voltage=0V", "HOLD voltage=3.3V", "HOLD voltage=3300mV",
    "HOLD voltage=.5V", "HOLD voltage=1.65e3mV", "HOLD voltage=+1V"};
  for (const char* line : valid) CHECK(parseCommand(line).kind != Kind::INVALID);
  const char* invalid[] = {"", "RUN", "follow", "STOP now", "FOLLOW extra", "TIMING", "TIMING MAYBE",
    "TIMING ON extra", "HOLD", "HOLD voltage=", "HOLD voltage=1", "HOLD amp=1V",
    "HOLD voltage=NaNV", "HOLD voltage=infV", "HOLD voltage=1oopsV", "HOLD voltage=0x1p0V",
    "HOLD voltage=3.30001V", "HOLD voltage=-0.1mV", "HOLD voltage=1e999V",
    "HOLD voltage=1e-999V", "HOLD voltage=1eV", "HOLD voltage=V", "HOLD voltage=1V extra"};
  for (const char* line : invalid) CHECK(parseCommand(line).kind == Kind::INVALID);
  CHECK(parseCommand(std::string(200, 'X').c_str()).kind == Kind::INVALID);
  CHECK(parseCommand("HOLD voltage=3300mV").voltage == FULL_SCALE_V);

  Fixture f;
  LineReader reader;
  const std::string oversized = "HOLD voltage=3.3V " + std::string(200, ' ') + "STOP\n";
  LineReader::Result result = LineReader::Result::NONE;
  for (char c : oversized) result = reader.feed(c);
  CHECK(result == LineReader::Result::OVERFLOW && reader.line()[0] == 0);
  CHECK(f.command("FOLLOW") == Reply::OK);
  f.tick(200);
  for (char c : std::string("STOP\r\n")) result = reader.feed(c);
  CHECK(result == LineReader::Result::LINE);
  CHECK(f.engine.execute(parseCommand(reader.line())) == Reply::OK);
  f.stopped(State::IDLE);
  for (char c : std::string("HOLD voltage=1V")) reader.feed(c);
  reader.feed('\0'); reader.feed('x');
  CHECK(reader.feed('\n') == LineReader::Result::OVERFLOW);
  // Invalid commands leave active output untouched, while STOP always dispatches.
  CHECK(f.command("HOLD voltage=1V") == Reply::OK);
  CHECK(f.command("ERASE ALL") == Reply::INVALID);
  CHECK(f.hw.output);
  CHECK(f.command("STOP") == Reply::OK);
  CHECK(f.command("STOP") == Reply::OK);
  f.hw.locked = true;
  CHECK(f.command("STOP") == Reply::OK);
  CHECK(!f.engine.snapshot().outputEnabled && f.hw.locked);
  f.hw.locked = false; // Commands and status preserve an already-masked IRQ state.
}

static void holdTimeoutAndTiming() {
  Fixture f;
  CHECK(f.command("HOLD voltage=1.65V") == Reply::OK);
  CHECK(f.hw.output && !f.hw.sampleTimer && !f.hw.converting && f.hw.runTimer);
  CHECK(f.hw.dac == static_cast<int>(lround(1650.0 / 0.4574)));
  CHECK(f.engine.snapshot().stats.samples == 0);
  f.hw.now = RUN_US;
  f.engine.onRunTimeout(); f.stopped(State::IDLE);
  CHECK(f.engine.snapshot().elapsedUs == RUN_US);
  CHECK(f.engine.snapshot().stopReason == StopReason::TIMEOUT);
  CHECK(f.command("FOLLOW") == Reply::OK);
  CHECK(f.command("TIMING ON") == Reply::OK);
  f.tick(ADC_MAX);
  CHECK(f.engine.snapshot().timing && !f.hw.timing);
  CHECK(f.command("TIMING OFF") == Reply::OK);
  CHECK(!f.engine.snapshot().timing);
  f.hw.now += RUN_US;
  f.engine.onRunTimeout(); f.stopped(State::IDLE);
  CHECK(f.engine.snapshot().stopReason == StopReason::TIMEOUT);
}

static void injectedFaults() {
  {
    Fixture f;
    CHECK(f.command("FOLLOW") == Reply::OK);
    f.engine.onSampleTick(); // No completed ADC conversion.
    f.stopped(State::FAULT);
    CHECK(f.engine.snapshot().lastFault == Fault::ADC_NOT_READY);
    CHECK(f.engine.snapshot().stats.adcMisses == 1);
    CHECK(f.command("FOLLOW") == Reply::NEED_STOP);
    CHECK(f.command("HOLD voltage=0V") == Reply::NEED_STOP);
    CHECK(f.command("STATUS") == Reply::OK);
    CHECK(f.command("STOP") == Reply::OK);
    CHECK(f.engine.snapshot().lastFault == Fault::ADC_NOT_READY);
    CHECK(f.command("FOLLOW") == Reply::OK);
    f.tick(0); CHECK(f.hw.output);
  }
  for (unsigned failAt : {1u, 2u}) {
    Fixture f; f.hw.failStartAt = failAt;
    const Reply reply = f.command("FOLLOW");
    if (failAt == 1) CHECK(reply == Reply::FAULTED);
    else { CHECK(reply == Reply::OK); f.tick(100); }
    f.stopped(State::FAULT);
    CHECK(f.engine.snapshot().lastFault == Fault::ADC_START);
    CHECK(f.engine.snapshot().stats.adcStartFailures == 1);
  }
  for (bool leaseFailure : {false, true}) {
    Fixture f;
    f.hw.sampleTimerOk = leaseFailure; f.hw.runTimerOk = !leaseFailure;
    CHECK(f.command("FOLLOW") == Reply::FAULTED);
    f.stopped(State::FAULT);
    CHECK(f.engine.snapshot().lastFault == (leaseFailure ? Fault::RUN_TIMER : Fault::SAMPLE_TIMER));
    CHECK(f.engine.snapshot().stats.timerFailures == 1);
  }
  {
    Fixture f; f.hw.runTimerOk = false;
    CHECK(f.command("HOLD voltage=3.3V") == Reply::FAULTED);
    f.stopped(State::FAULT); CHECK(f.hw.writes == 0);
  }
  for (int invalid : {-1, 4096}) {
    Fixture f; CHECK(f.command("FOLLOW") == Reply::OK);
    f.tick(invalid); f.stopped(State::FAULT);
    CHECK(f.engine.snapshot().lastFault == Fault::ADC_RANGE && f.hw.writes == 0);
  }
  {
    Fixture f; CHECK(f.command("FOLLOW") == Reply::OK);
    f.hw.writeCycles = SAMPLE_US * f.hw.cyclesPerUs() + 1;
    f.tick(100); f.stopped(State::FAULT);
    CHECK(f.engine.snapshot().lastFault == Fault::CALLBACK_OVERRUN);
    CHECK(f.engine.snapshot().stats.overruns == 1);
  }
  {
    Fixture f;
    f.hw.cycle = UINT32_MAX - 100;
    CHECK(f.command("FOLLOW") == Reply::OK);
    f.tick(100); f.tick(200);
    CHECK(f.engine.snapshot().stats.overruns == 0); // DWT wrap is unsigned-safe.
    CHECK(f.hw.output);
  }
  {
    FakeHardware hw; hw.setupOk = false; Engine<FakeHardware> e(hw);
    CHECK(!e.initialize(0.4574)); CHECK(e.snapshot().lastFault == Fault::SETUP);
    CHECK(e.execute(parseCommand("STOP")) == Reply::OK);
    CHECK(e.execute(parseCommand("FOLLOW")) == Reply::FAULTED);
  }
  for (double invalid : {0.0, -1.0, 0.01, std::numeric_limits<double>::infinity(),
                         std::numeric_limits<double>::quiet_NaN()}) {
    FakeHardware hw; Engine<FakeHardware> e(hw);
    CHECK(!e.initialize(invalid)); CHECK(e.snapshot().state == State::FAULT && !hw.output);
  }
}

int main() {
  try {
    mappingAndPipeline(); commandsAndLines(); holdTimeoutAndTiming(); injectedFaults();
    std::cout << "PASS: " << checks << " checks; actual production engine/parser; "
      "all ADC codes, bounds, CLI/line rejection, HOLD, STOP/pending callbacks, timeout, "
      "fault latch, ADC/setup/timer failures, overrun, and cycle wrap.\n";
    std::cout << "Host simulation only: no Teensy peripheral, wiring, timing, or noise validation.\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n'; return 1;
  }
}
