#ifndef STIMULUSJIMULUS_FOLLOW_BENCH_CORE_H
#define STIMULUSJIMULUS_FOLLOW_BENCH_CORE_H

// Hardware-independent production core, also exercised by the host tests.
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

namespace FollowBench {

constexpr uint32_t SAMPLE_US = 50;
constexpr uint32_t RUN_US = 30000000;
constexpr uint16_t ADC_MAX = 4095;
constexpr double FULL_SCALE_V = 3.3;
constexpr size_t LINE_CAPACITY = 96;

enum class State : uint8_t { IDLE, FOLLOW, HOLD, FAULT };
enum class Fault : uint8_t {
  NONE, SETUP, MAPPING, ADC_START, ADC_NOT_READY, ADC_RANGE,
  SAMPLE_TIMER, RUN_TIMER, CALLBACK_OVERRUN
};
enum class StopReason : uint8_t { BOOT, COMMAND, TIMEOUT, FAULT };
enum class Kind : uint8_t { INVALID, HELP, FOLLOW, HOLD, STOP, STATUS, TIMING };
enum class Reply : uint8_t { OK, BUSY, NEED_STOP, INVALID, FAULTED };

struct Command {
  Kind kind = Kind::INVALID;
  double voltage = 0.0;
  bool timing = false;
};

inline bool parseVoltage(const char* value, double& volts) {
  // Decimal syntax only; strtod alone would also admit hex, NaN, and infinity.
  const char* p = value;
  if (*p == '+' || *p == '-') ++p;
  bool digits = false;
  while (*p >= '0' && *p <= '9') { digits = true; ++p; }
  if (*p == '.') {
    ++p;
    while (*p >= '0' && *p <= '9') { digits = true; ++p; }
  }
  if (!digits) return false;
  if (*p == 'e' || *p == 'E') {
    ++p;
    if (*p == '+' || *p == '-') ++p;
    const char* exponent = p;
    while (*p >= '0' && *p <= '9') ++p;
    if (p == exponent) return false;
  }
  double divisor;
  if (strcmp(p, "V") == 0) divisor = 1.0;
  else if (strcmp(p, "mV") == 0) divisor = 1000.0;
  else return false;
  errno = 0;
  char* end = nullptr;
  const double number = strtod(value, &end);
  if (end != p || errno == ERANGE || !isfinite(number)) return false;
  const double converted = number / divisor;
  if (!isfinite(converted) || converted < 0.0 || converted > FULL_SCALE_V) return false;
  volts = converted;
  return true;
}

inline Command parseCommand(const char* line) {
  Command result;
  size_t length = 0;
  while (length < LINE_CAPACITY && line[length]) ++length;
  if (length == LINE_CAPACITY) return result;
  char work[LINE_CAPACITY];
  memcpy(work, line, length + 1);
  char* tokens[3] = {};
  unsigned count = 0;
  char* p = work;
  while (*p) {
    while (*p == ' ' || *p == '\t') ++p;
    if (!*p) break;
    if (count == 3) return result;
    tokens[count++] = p;
    while (*p && *p != ' ' && *p != '\t') ++p;
    if (*p) *p++ = 0;
  }
  if (count == 1) {
    if (!strcmp(tokens[0], "HELP")) result.kind = Kind::HELP;
    else if (!strcmp(tokens[0], "FOLLOW")) result.kind = Kind::FOLLOW;
    else if (!strcmp(tokens[0], "STOP")) result.kind = Kind::STOP;
    else if (!strcmp(tokens[0], "STATUS")) result.kind = Kind::STATUS;
  } else if (count == 2) {
    if (!strcmp(tokens[0], "HOLD") && !strncmp(tokens[1], "voltage=", 8)
        && parseVoltage(tokens[1] + 8, result.voltage)) result.kind = Kind::HOLD;
    else if (!strcmp(tokens[0], "TIMING")) {
      if (!strcmp(tokens[1], "ON")) { result.kind = Kind::TIMING; result.timing = true; }
      else if (!strcmp(tokens[1], "OFF")) result.kind = Kind::TIMING;
    }
  }
  return result;
}

class LineReader {
 public:
  enum class Result : uint8_t { NONE, LINE, OVERFLOW };
  Result feed(char c) {
    if (c == '\r') return Result::NONE;
    if (c == '\n') {
      buffer_[length_] = 0;
      length_ = 0;
      if (dropping_) { dropping_ = false; buffer_[0] = 0; return Result::OVERFLOW; }
      return Result::LINE;
    }
    // Reject embedded NUL and other controls rather than executing a prefix.
    if ((static_cast<unsigned char>(c) < 32 && c != '\t') || c == 127) dropping_ = true;
    if (!dropping_) {
      if (length_ < LINE_CAPACITY - 1) buffer_[length_++] = c;
      else dropping_ = true;
    }
    return Result::NONE;
  }
  const char* line() const { return buffer_; }
 private:
  char buffer_[LINE_CAPACITY] = {};
  size_t length_ = 0;
  bool dropping_ = false;
};

struct Stats {
  uint32_t samples = 0;
  uint32_t callbacks = 0;
  uint32_t adcMin = ADC_MAX;
  uint32_t adcMax = 0;
  uint32_t railLow = 0;
  uint32_t railHigh = 0;
  uint32_t adcMisses = 0;
  uint32_t adcStartFailures = 0;
  uint32_t timerFailures = 0;
  uint32_t overruns = 0;
  uint32_t maxCallbackCycles = 0;
  uint32_t maxTickGapCycles = 0;
};

struct Snapshot {
  State state;
  Fault lastFault;
  StopReason stopReason;
  bool timing;
  bool outputEnabled;
  uint32_t elapsedUs;
  int16_t lastDac;
  Stats stats;
};

template<class Hardware> class Engine {
 public:
  explicit Engine(Hardware& hardware) : hw_(hardware) {}

  bool initialize(double millivoltsPerDac) {
    Guard guard(hw_);
    ready_ = false;
    if (!isfinite(millivoltsPerDac) || millivoltsPerDac <= 0.0) {
      shutDown(State::FAULT, StopReason::FAULT, Fault::MAPPING);
      return false;
    }
    const double last = FULL_SCALE_V * 1000.0 / millivoltsPerDac;
    if (!isfinite(last) || last > 32767.0) {
      shutDown(State::FAULT, StopReason::FAULT, Fault::MAPPING);
      return false;
    }
    maxDac_ = static_cast<int16_t>(lround(last));
    mvPerDac_ = millivoltsPerDac;
    ready_ = maxDac_ > 0 && hw_.configured();
    if (!ready_) shutDown(State::FAULT, StopReason::FAULT, Fault::SETUP);
    else shutDown(State::IDLE, StopReason::BOOT, Fault::NONE);
    return ready_;
  }

  Reply execute(const Command& command) {
    Guard guard(hw_);
    switch (command.kind) {
      case Kind::STOP:
        shutDown(State::IDLE, StopReason::COMMAND, Fault::NONE);
        return Reply::OK;
      case Kind::TIMING:
        timing_ = command.timing;
        if (!timing_) hw_.timingPin(false);
        return Reply::OK;
      case Kind::HELP: case Kind::STATUS: return Reply::OK;
      case Kind::FOLLOW: return start(false, 0.0);
      case Kind::HOLD: return start(true, command.voltage);
      default: return Reply::INVALID;
    }
  }

  void onSampleTick() {
    if (state_ != State::FOLLOW) return;
    const uint32_t began = hw_.cycles();
    if (timing_) hw_.timingPin(true);
    if (haveTick_) {
      const uint32_t gap = began - previousTick_;
      if (gap > stats_.maxTickGapCycles) stats_.maxTickGapCycles = gap;
    }
    previousTick_ = began;
    haveTick_ = true;
    ++stats_.callbacks;

    const Fault fault = sampleStep();
    if (fault != Fault::NONE) shutDown(State::FAULT, StopReason::FAULT, fault);
    uint32_t duration = hw_.cycles() - began;
    if (duration > SAMPLE_US * hw_.cyclesPerUs()) {
      ++stats_.overruns;
      if (state_ == State::FOLLOW)
        shutDown(State::FAULT, StopReason::FAULT, Fault::CALLBACK_OVERRUN);
      duration = hw_.cycles() - began;
    }
    if (duration > stats_.maxCallbackCycles) stats_.maxCallbackCycles = duration;
    hw_.timingPin(false);
  }

  void onRunTimeout() {
    if (state_ == State::FOLLOW || state_ == State::HOLD)
      shutDown(State::IDLE, StopReason::TIMEOUT, Fault::NONE);
  }

  Snapshot snapshot() {
    Guard guard(hw_);
    Snapshot result;
    result.state = state_;
    result.lastFault = lastFault_;
    result.stopReason = stopReason_;
    result.timing = timing_;
    result.outputEnabled = outputEnabled_;
    result.elapsedUs = active() ? hw_.microsNow() - beganUs_ : elapsedUs_;
    result.lastDac = lastDac_;
#define FOLLOW_BENCH_COPY(field) result.stats.field = stats_.field
    FOLLOW_BENCH_COPY(samples); FOLLOW_BENCH_COPY(callbacks);
    FOLLOW_BENCH_COPY(adcMin); FOLLOW_BENCH_COPY(adcMax);
    FOLLOW_BENCH_COPY(railLow); FOLLOW_BENCH_COPY(railHigh);
    FOLLOW_BENCH_COPY(adcMisses); FOLLOW_BENCH_COPY(adcStartFailures);
    FOLLOW_BENCH_COPY(timerFailures); FOLLOW_BENCH_COPY(overruns);
    FOLLOW_BENCH_COPY(maxCallbackCycles); FOLLOW_BENCH_COPY(maxTickGapCycles);
#undef FOLLOW_BENCH_COPY
    return result;
  }

  int16_t mappedDac(uint16_t raw) const {
    return static_cast<int16_t>((static_cast<uint32_t>(raw) * maxDac_ + ADC_MAX / 2) / ADC_MAX);
  }

 private:
  class Guard {
   public:
    explicit Guard(Hardware& hardware) : hardware_(hardware), mask_(hardware.lock()) {}
    ~Guard() { hardware_.unlock(mask_); }
   private:
    Hardware& hardware_;
    uint32_t mask_;
  };
  bool active() const { return state_ == State::FOLLOW || state_ == State::HOLD; }

  Reply start(bool hold, double volts) {
    if (hold && (!isfinite(volts) || volts < 0.0 || volts > FULL_SCALE_V)) return Reply::INVALID;
    if (state_ == State::FAULT) return Reply::NEED_STOP;
    if (active()) return Reply::BUSY;
    if (!ready_ || !hw_.configured()) {
      shutDown(State::FAULT, StopReason::FAULT, Fault::SETUP);
      return Reply::FAULTED;
    }
    hw_.groundOutputs();
    hw_.stopAdc();
    resetStats();
    beganUs_ = hw_.microsNow();
    elapsedUs_ = 0;
    haveTick_ = false;
    outputEnabled_ = false;
    state_ = hold ? State::HOLD : State::FOLLOW;
    if (!hold && !hw_.startAdc()) {
      ++stats_.adcStartFailures;
      shutDown(State::FAULT, StopReason::FAULT, Fault::ADC_START);
      return Reply::FAULTED;
    }
    if (!hw_.startRunTimer()) {
      ++stats_.timerFailures;
      shutDown(State::FAULT, StopReason::FAULT, Fault::RUN_TIMER);
      return Reply::FAULTED;
    }
    if (hold) {
      const double code = volts * 1000.0 / mvPerDac_;
      // Validate before any narrowing, even though command parsing is also strict.
      if (!isfinite(code) || code < 0.0 || code > 32767.0) {
        shutDown(State::FAULT, StopReason::FAULT, Fault::MAPPING);
        return Reply::FAULTED;
      }
      lastDac_ = static_cast<int16_t>(lround(code));
      hw_.writeDac(lastDac_);
      hw_.enableOutput();
      outputEnabled_ = true;
      hw_.led(true);
    } else if (!hw_.startSampleTimer()) {
      ++stats_.timerFailures;
      shutDown(State::FAULT, StopReason::FAULT, Fault::SAMPLE_TIMER);
      return Reply::FAULTED;
    }
    return Reply::OK;
  }

  Fault sampleStep() {
    if (!hw_.adcComplete()) { ++stats_.adcMisses; return Fault::ADC_NOT_READY; }
    const int32_t raw = hw_.readAdc();
    if (raw < 0 || raw > ADC_MAX) return Fault::ADC_RANGE;
    if (static_cast<uint32_t>(raw) < stats_.adcMin) stats_.adcMin = raw;
    if (static_cast<uint32_t>(raw) > stats_.adcMax) stats_.adcMax = raw;
    if (raw == 0) ++stats_.railLow;
    if (raw == ADC_MAX) ++stats_.railHigh;
    lastDac_ = mappedDac(static_cast<uint16_t>(raw));
    hw_.writeDac(lastDac_);
    if (!outputEnabled_) {
      hw_.enableOutput();
      outputEnabled_ = true;
      hw_.led(true);
    }
    ++stats_.samples;
    if (!hw_.startAdc()) { ++stats_.adcStartFailures; return Fault::ADC_START; }
    return Fault::NONE;
  }

  void shutDown(State target, StopReason reason, Fault fault) {
    if (active()) elapsedUs_ = hw_.microsNow() - beganUs_;
    state_ = target; // Gate pending callbacks before touching any resources.
    stopReason_ = reason;
    if (fault != Fault::NONE) lastFault_ = fault;
    hw_.stopSampleTimer();
    hw_.stopRunTimer();
    hw_.stopAdc();
    hw_.groundOutputs();
    hw_.timingPin(false);
    hw_.led(false);
    outputEnabled_ = false;
  }

  void resetStats() {
    stats_.samples = stats_.callbacks = 0;
    stats_.adcMin = ADC_MAX; stats_.adcMax = 0;
    stats_.railLow = stats_.railHigh = 0;
    stats_.adcMisses = stats_.adcStartFailures = 0;
    stats_.timerFailures = stats_.overruns = 0;
    stats_.maxCallbackCycles = stats_.maxTickGapCycles = 0;
  }

  Hardware& hw_;
  bool ready_ = false;
  int16_t maxDac_ = 0;
  double mvPerDac_ = 0.0;
  volatile State state_ = State::IDLE;
  volatile Fault lastFault_ = Fault::NONE;
  volatile StopReason stopReason_ = StopReason::BOOT;
  volatile bool timing_ = false;
  volatile bool outputEnabled_ = false;
  volatile int16_t lastDac_ = 0;
  volatile Stats stats_;
  uint32_t beganUs_ = 0;
  uint32_t elapsedUs_ = 0;
  uint32_t previousTick_ = 0;
  bool haveTick_ = false;
};

inline const char* stateName(State state) {
  switch (state) {
    case State::IDLE: return "IDLE";
    case State::FOLLOW: return "FOLLOW";
    case State::HOLD: return "HOLD";
    default: return "FAULT";
  }
}
inline const char* faultName(Fault fault) {
  switch (fault) {
    case Fault::NONE: return "NONE";
    case Fault::SETUP: return "SETUP";
    case Fault::MAPPING: return "MAPPING";
    case Fault::ADC_START: return "ADC_START";
    case Fault::ADC_NOT_READY: return "ADC_NOT_READY";
    case Fault::ADC_RANGE: return "ADC_RANGE";
    case Fault::SAMPLE_TIMER: return "SAMPLE_TIMER";
    case Fault::RUN_TIMER: return "RUN_TIMER";
    default: return "CALLBACK_OVERRUN";
  }
}
inline const char* stopName(StopReason reason) {
  switch (reason) {
    case StopReason::BOOT: return "BOOT";
    case StopReason::COMMAND: return "COMMAND";
    case StopReason::TIMEOUT: return "TIMEOUT";
    default: return "FAULT";
  }
}

} // namespace FollowBench
#endif
