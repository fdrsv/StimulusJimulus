/*
 * stimjimPulser_step2 (RAM-safe)
 *   - Store only Gaussian parameters per slot; generate the DAC sample table
 *     into ONE shared buffer when you ARM that slot (or just before RUN).
 *
 * Workflow:
 *   DEF ... -> stored in slot (parameters only)
 *   ARM #   -> selects slot; if GAUSS, precomputes samples into shared buffer and prints details
 *   RUN     -> plays armed slot (GAUSS/TRAIN timer-driven; SQUARE blocking)
 *   STOP    -> immediate stop + ground
 *
 * Legacy compatibility: keeps S/T/U/R/M/B/C/D commands in simplified form.
 */

#include <Stimjim.h>
#include <math.h>
#include <string.h>

// ---------------- Existing pulse-train support ----------------
#define PT_ARRAY_LENGTH 100
#define MAX_NUM_STAGES 10

static char comBuf[1000];
static int bytesRecvd = 0;

struct PulseTrain {
  unsigned int mode[2];
  unsigned long period;                          // usec
  unsigned long duration;                        // usec
  int nStages;
  int amplitude[2][MAX_NUM_STAGES];              // mV or uA
  unsigned int stageDuration[MAX_NUM_STAGES];    // usec
  unsigned long trainStartTime;                  // usec
  int nPulses;
  int measuredAmplitude[4][MAX_NUM_STAGES];      // not used by new CLI; kept for legacy
};

volatile PulseTrain PTs[PT_ARRAY_LENGTH];
volatile PulseTrain *activePT0, *activePT1;
IntervalTimer IT0, IT1;
static volatile bool IT0_running = false;
static volatile bool IT1_running = false;

// Legacy trigger mapping (R0/R1 -> PulseTrain index)
int triggerTargetPTs[2] = {-1, -1};

// ---------------- New CLI "stim slots" ------------------------
enum StimType : uint8_t { ST_EMPTY=0, ST_SQUARE=1, ST_GAUSS=2, ST_TRAIN=3 };
static const int SLOT_COUNT = 100;

// Shared Gaussian sample buffer (RAM)
static const int GAUSS_NMAX = 4096;
static int16_t gauss_dac0[GAUSS_NMAX];
static int16_t gauss_dac1[GAUSS_NMAX];
static volatile uint16_t gauss_N_armed = 0;
static volatile uint32_t gauss_dt_us_armed = 0;
static volatile uint8_t gauss_chMask_armed = 0;
static volatile uint8_t gauss_mode_armed = 0; // 0 V, 1 I

// ---------------- Specs ------------------------
struct SquareSpec {
  uint8_t chMask;     // bit0=ch0, bit1=ch1
  uint8_t mode;       // 0=V, 1=I
  int32_t amp;        // mV or uA
  uint32_t width_us;
};

struct GaussSpec {
  uint8_t chMask;
  uint8_t mode;       // 0=V, 1=I
  uint32_t dur_us;
  uint32_t dt_us;
  int32_t amp;        // mV or uA
  int32_t vo;         // baseline offset
  uint32_t sigma_us;  // user-defined
  uint16_t N;         // derived
  uint32_t crc32;     // over parameters (not samples)
};

struct TrainSpec {
  uint8_t chMask;
  uint32_t period_us;    // derived from freq_hz
  uint32_t train_us;
  int32_t ph1_uA;
  uint32_t ph1_us;
  int32_t ph2_uA;
  uint32_t ph2_us;
  uint32_t ipg_us;
};

struct Slot {
  StimType type;
  union {
    SquareSpec sq;
    GaussSpec  gs;
    TrainSpec  tr;
  } u;
};

static Slot slots[SLOT_COUNT];
static int armedSlot = -1;

// ---------------- New playback timers/state ------------------
static IntervalTimer waveTimer;
static volatile bool waveRunning = false;
static volatile uint16_t waveIdx = 0;

static IntervalTimer trainTimer;
static volatile bool trainRunning = false;
static volatile uint32_t trainStartUs = 0;
static volatile uint32_t trainStopUs  = 0;
static volatile uint8_t trainChMask = 0;
static volatile uint32_t trainPeriodUs = 0;
static volatile int32_t trainPh1_uA = 0, trainPh2_uA = 0;
static volatile uint32_t trainPh1_us = 0, trainPh2_us = 0, trainIpg_us = 0;

// Trigger mapping for IN0/IN1 -> slot (GAUSS/TRAIN only)
static volatile int triggerSlot[2] = {-1, -1};

// ---------------- Utility: safe stop and ground ----------------
static inline void groundAllOutputs() {
  Stimjim.writeToDacs((int16_t)Stimjim.voltageOffsets[0], (int16_t)Stimjim.voltageOffsets[1]);
  Stimjim.setOutputMode(0, 3);
  Stimjim.setOutputMode(1, 3);
}

static inline void stopAllTimers() {
  IT0.end(); IT1.end();
  waveTimer.end(); trainTimer.end();
  IT0_running = false; IT1_running = false;
  waveRunning = false; trainRunning = false;
}

static inline void stopAllAndGround() {
  stopAllTimers();
  digitalWriteFast(LED0, LOW);
  digitalWriteFast(LED1, LOW);
  groundAllOutputs();
}

// ---------------- CRC32 helper ----------------------
static uint32_t crc32_update(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  while (len--) {
    crc ^= *data++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320UL & (-(int)(crc & 1)));
  }
  return ~crc;
}

static bool streq(const char* a, const char* b) { return strcmp(a,b)==0; }

// ---------------- Parsing helpers --------------------
static bool parse_int32(const char* s, int32_t* out) {
  if (!s || !*s) return false;
  char* endp = nullptr;
  long v = strtol(s, &endp, 10);
  if (endp == s) return false;
  *out = (int32_t)v;
  return true;
}

static bool parse_uint32(const char* s, uint32_t* out) {
  if (!s || !*s) return false;
  char* endp = nullptr;
  unsigned long v = strtoul(s, &endp, 10);
  if (endp == s) return false;
  *out = (uint32_t)v;
  return true;
}

static uint8_t parse_chmask(const char* s) {
  if (!s) return 0;
  if (streq(s,"0")) return 0x1;
  if (streq(s,"1")) return 0x2;
  if (streq(s,"01") || streq(s,"10") || streq(s,"both")) return 0x3;
  return 0;
}

static bool parse_mode_vi(const char* s, uint8_t* outMode) {
  if (!s) return false;
  if (streq(s,"V") || streq(s,"v") || streq(s,"0")) { *outMode = 0; return true; }
  if (streq(s,"I") || streq(s,"i") || streq(s,"1")) { *outMode = 1; return true; }
  return false;
}

static bool parse_edge(const char* s, int* outEdge) {
  if (!s) return false;
  if (streq(s,"RISE") || streq(s,"RISING")) { *outEdge = RISING; return true; }
  if (streq(s,"FALL") || streq(s,"FALLING")) { *outEdge = FALLING; return true; }
  return false;
}

static int tokenize(char* line, char* toks[], int maxToks) {
  int n = 0;
  char* p = strtok(line, " \t\r\n");
  while (p && n < maxToks) {
    toks[n++] = p;
    p = strtok(nullptr, " \t\r\n");
  }
  return n;
}

static bool split_kv(const char* tok, const char** key, const char** val) {
  const char* eq = strchr(tok, '=');
  if (!eq) return false;
  *key = tok;
  *val = eq + 1;
  return true;
}

// ---------------- Printing ----------------------------
static void print_slot_brief(int i) {
  Slot& s = slots[i];
  if (s.type == ST_EMPTY) return;
  Serial.print("SLOT "); Serial.print(i); Serial.print(" type=");
  if (s.type == ST_SQUARE) Serial.print("SQUARE");
  else if (s.type == ST_GAUSS) Serial.print("GAUSS");
  else if (s.type == ST_TRAIN) Serial.print("TRAIN");
  Serial.println();
}

static void print_slot_details(int i) {
  if (i < 0 || i >= SLOT_COUNT) { Serial.println("ERR SHOW code=RANGE msg=\"slot out of range\""); return; }
  Slot& s = slots[i];
  if (s.type == ST_EMPTY) { Serial.print("OK SHOW slot="); Serial.print(i); Serial.println(" empty=1"); return; }
  Serial.print("OK SHOW slot="); Serial.print(i); Serial.print(" type=");
  if (s.type == ST_SQUARE) {
    Serial.print("SQUARE ");
    Serial.print("ch="); Serial.print((s.u.sq.chMask==3)?"01":(s.u.sq.chMask==2)?"1":"0"); Serial.print(" ");
    Serial.print("mode="); Serial.print(s.u.sq.mode? "I":"V"); Serial.print(" ");
    if (s.u.sq.mode==0) { Serial.print("amp_mV="); Serial.print(s.u.sq.amp); }
    else { Serial.print("amp_uA="); Serial.print(s.u.sq.amp); }
    Serial.print(" width_us="); Serial.print(s.u.sq.width_us);
    Serial.println();
  } else if (s.type == ST_GAUSS) {
    Serial.print("GAUSS ");
    Serial.print("ch="); Serial.print((s.u.gs.chMask==3)?"01":(s.u.gs.chMask==2)?"1":"0"); Serial.print(" ");
    Serial.print("mode="); Serial.print(s.u.gs.mode? "I":"V"); Serial.print(" ");
    Serial.print("dur_us="); Serial.print(s.u.gs.dur_us); Serial.print(" ");
    Serial.print("dt_us="); Serial.print(s.u.gs.dt_us); Serial.print(" ");
    if (s.u.gs.mode==0) { Serial.print("amp_mV="); Serial.print(s.u.gs.amp); Serial.print(" vo_mV="); Serial.print(s.u.gs.vo); }
    else { Serial.print("amp_uA="); Serial.print(s.u.gs.amp); Serial.print(" vo_uA="); Serial.print(s.u.gs.vo); }
    Serial.print(" sigma_us="); Serial.print(s.u.gs.sigma_us); Serial.print(" ");
    Serial.print("N="); Serial.print(s.u.gs.N); Serial.print(" ");
    Serial.print("crc="); Serial.println(s.u.gs.crc32, HEX);
  } else if (s.type == ST_TRAIN) {
    Serial.print("TRAIN ");
    Serial.print("ch="); Serial.print((s.u.tr.chMask==3)?"01":(s.u.tr.chMask==2)?"1":"0"); Serial.print(" ");
    Serial.print("mode=I ");
    Serial.print("period_us="); Serial.print(s.u.tr.period_us); Serial.print(" ");
    Serial.print("train_us="); Serial.print(s.u.tr.train_us); Serial.print(" ");
    Serial.print("ph1_uA="); Serial.print(s.u.tr.ph1_uA); Serial.print(" ph1_us="); Serial.print(s.u.tr.ph1_us); Serial.print(" ");
    Serial.print("ph2_uA="); Serial.print(s.u.tr.ph2_uA); Serial.print(" ph2_us="); Serial.print(s.u.tr.ph2_us); Serial.print(" ");
    Serial.print("ipg_us="); Serial.println(s.u.tr.ipg_us);
  }
}

static void print_armed() {
  if (armedSlot < 0) { Serial.println("OK ARM none=1"); return; }
  Serial.print("OK ARM slot="); Serial.println(armedSlot);
  print_slot_details(armedSlot);
}

// ---------------- Gaussian table generation on ARM ----------------
static bool arm_gauss_compute(const GaussSpec* gs) {
  if (!gs) return false;
  if (gs->N < 2 || gs->N > GAUSS_NMAX) return false;
  const double mu = (double)gs->dur_us / 2.0;
  const double sig = (double)gs->sigma_us;
  if (sig <= 0) return false;
  const double denom = 2.0 * sig * sig;

  for (uint16_t i = 0; i < gs->N; i++) {
    double t = (double)i * (double)gs->dt_us;
    double x = t - mu;
    double y = (double)gs->amp * exp(-(x*x)/denom) + (double)gs->vo;
    long v = lround(y);

    if (gs->mode == 0) {
      gauss_dac0[i] = (int16_t)((double)v / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[0]);
      gauss_dac1[i] = (int16_t)((double)v / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[1]);
    } else {
      gauss_dac0[i] = (int16_t)((double)v / MICROAMPS_PER_DAC + Stimjim.currentOffsets[0]);
      gauss_dac1[i] = (int16_t)((double)v / MICROAMPS_PER_DAC + Stimjim.currentOffsets[1]);
    }
  }

  gauss_N_armed = gs->N;
  gauss_dt_us_armed = gs->dt_us;
  gauss_chMask_armed = gs->chMask;
  gauss_mode_armed = gs->mode;
  return true;
}

// ---------------- Playback: Gaussian ISR ----------------------
void waveISR() {
  if (!waveRunning) return;
  uint16_t i = waveIdx;
  if (i >= gauss_N_armed) {
    waveTimer.end();
    waveRunning = false;
    groundAllOutputs();
    return;
  }
  if (gauss_chMask_armed & 0x1) Stimjim.writeToDac(0, gauss_dac0[i]);
  if (gauss_chMask_armed & 0x2) Stimjim.writeToDac(1, gauss_dac1[i]);
  waveIdx = i + 1;
}

// ---------------- Playback: Train ISR -------------------------
void trainISR() {
  if (!trainRunning) return;
  uint32_t now = micros();
  if ((int32_t)(now - trainStopUs) >= 0) {
    trainTimer.end();
    trainRunning = false;
    groundAllOutputs();
    return;
  }

  // Current mode on active channels
  if (trainChMask & 0x1) Stimjim.setOutputMode(0, 1);
  if (trainChMask & 0x2) Stimjim.setOutputMode(1, 1);

  int16_t dac_ph1_0 = (int16_t)(trainPh1_uA / MICROAMPS_PER_DAC + Stimjim.currentOffsets[0]);
  int16_t dac_ph1_1 = (int16_t)(trainPh1_uA / MICROAMPS_PER_DAC + Stimjim.currentOffsets[1]);
  int16_t dac_ph2_0 = (int16_t)(trainPh2_uA / MICROAMPS_PER_DAC + Stimjim.currentOffsets[0]);
  int16_t dac_ph2_1 = (int16_t)(trainPh2_uA / MICROAMPS_PER_DAC + Stimjim.currentOffsets[1]);

  if (trainChMask & 0x1) Stimjim.writeToDac(0, dac_ph1_0);
  if (trainChMask & 0x2) Stimjim.writeToDac(1, dac_ph1_1);
  delayMicroseconds(trainPh1_us);

  if (trainIpg_us) {
    if (trainChMask & 0x1) Stimjim.writeToDac(0, (int16_t)Stimjim.currentOffsets[0]);
    if (trainChMask & 0x2) Stimjim.writeToDac(1, (int16_t)Stimjim.currentOffsets[1]);
    delayMicroseconds(trainIpg_us);
  }

  if (trainChMask & 0x1) Stimjim.writeToDac(0, dac_ph2_0);
  if (trainChMask & 0x2) Stimjim.writeToDac(1, dac_ph2_1);
  delayMicroseconds(trainPh2_us);

  // baseline between pulses
  if (trainChMask & 0x1) Stimjim.writeToDac(0, (int16_t)Stimjim.currentOffsets[0]);
  if (trainChMask & 0x2) Stimjim.writeToDac(1, (int16_t)Stimjim.currentOffsets[1]);
  Stimjim.setOutputMode(0, 3);
  Stimjim.setOutputMode(1, 3);
}

// ---------------- Legacy pulse engine (kept minimal) ----------
volatile PulseTrain* clearPulseTrainHistory(volatile PulseTrain* PT) {
  PT->nPulses = 0;
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < MAX_NUM_STAGES; j++)
      PT->measuredAmplitude[i][j] = 0;
  return PT;
}

int pulse (volatile PulseTrain* PT) {
  if (micros() - PT->trainStartTime >= PT->duration) return 0;
  if (PT->nStages == 0) { PT->nPulses++; return 1; }

  int dac0val = PT->amplitude[0][0] / ((!PT->mode[0]) ? MILLIVOLTS_PER_DAC : MICROAMPS_PER_DAC)
                + ((PT->mode[0]) ? Stimjim.currentOffsets[0] : Stimjim.voltageOffsets[0]);
  int dac1val = PT->amplitude[1][0] / ((!PT->mode[1]) ? MILLIVOLTS_PER_DAC : MICROAMPS_PER_DAC)
                + ((PT->mode[1]) ? Stimjim.currentOffsets[1] : Stimjim.voltageOffsets[1]);

  if (PT->mode[0] < 2 && PT->mode[1] < 2) Stimjim.writeToDacs(dac0val, dac1val);
  else if (PT->mode[0] < 2) Stimjim.writeToDac(0, dac0val);
  else if (PT->mode[1] < 2) Stimjim.writeToDac(1, dac1val);

  if (PT->mode[0] < 2) Stimjim.setOutputMode(0, PT->mode[0]);
  if (PT->mode[1] < 2) Stimjim.setOutputMode(1, PT->mode[1]);

  for (int i = 0; i < PT->nStages; i++) {
    delayMicroseconds(PT->stageDuration[i]);
    if (i + 1 < PT->nStages) {
      dac0val = PT->amplitude[0][i+1] / ((!PT->mode[0]) ? MILLIVOLTS_PER_DAC : MICROAMPS_PER_DAC)
                + ((PT->mode[0]) ? Stimjim.currentOffsets[0] : Stimjim.voltageOffsets[0]);
      dac1val = PT->amplitude[1][i+1] / ((!PT->mode[1]) ? MILLIVOLTS_PER_DAC : MICROAMPS_PER_DAC)
                + ((PT->mode[1]) ? Stimjim.currentOffsets[1] : Stimjim.voltageOffsets[1]);
      if (PT->mode[0] < 2 && PT->mode[1] < 2) Stimjim.writeToDacs(dac0val, dac1val);
      else if (PT->mode[0] < 2) Stimjim.writeToDac(0, dac0val);
      else if (PT->mode[1] < 2) Stimjim.writeToDac(1, dac1val);
    }
  }
  if (PT->mode[0] < 2) Stimjim.setOutputMode(0, 3);
  if (PT->mode[1] < 2) Stimjim.setOutputMode(1, 3);
  PT->nPulses++;
  return 1;
}

void pulse0() { if (!pulse(activePT0)) { IT0.end(); IT0_running=false; } }
void pulse1() { if (!pulse(activePT1)) { IT1.end(); IT1_running=false; } }

void startIT0(int ptIndex) {
  activePT0 = clearPulseTrainHistory(&PTs[ptIndex]);
  activePT0->trainStartTime = micros();
  IT0.begin(pulse0, activePT0->period);
  IT0_running = true;
  digitalWriteFast(LED0, HIGH);
}
void startIT1(int ptIndex) {
  activePT1 = clearPulseTrainHistory(&PTs[ptIndex]);
  activePT1->trainStartTime = micros();
  IT1.begin(pulse1, activePT1->period);
  IT1_running = true;
  digitalWriteFast(LED1, HIGH);
}
void startIT0ViaInputTrigger() { if (triggerTargetPTs[0] >= 0) startIT0(triggerTargetPTs[0]); }
void startIT1ViaInputTrigger() { if (triggerTargetPTs[1] >= 0) startIT1(triggerTargetPTs[1]); }

// ---------------- New Trigger ISRs (IN0/IN1 -> slot) ----------
void startSlotFromTrigger0() {
  int s = triggerSlot[0];
  if (s < 0 || s >= SLOT_COUNT) return;
  if (waveRunning || trainRunning || IT0_running || IT1_running) return;
  if (slots[s].type == ST_EMPTY) return;
  if (slots[s].type == ST_SQUARE) return; // v1: no square via trigger
  armedSlot = s;
  // start without prints
  groundAllOutputs();
  if (slots[s].type == ST_GAUSS) {
    if (!arm_gauss_compute(&slots[s].u.gs)) return;
    if (gauss_chMask_armed & 0x1) Stimjim.setOutputMode(0, gauss_mode_armed);
    if (gauss_chMask_armed & 0x2) Stimjim.setOutputMode(1, gauss_mode_armed);
    waveIdx = 0; waveRunning = true;
    waveTimer.begin(waveISR, gauss_dt_us_armed);
  } else if (slots[s].type == ST_TRAIN) {
    TrainSpec* tr = &slots[s].u.tr;
    trainChMask = tr->chMask;
    trainPeriodUs = tr->period_us;
    trainPh1_uA = tr->ph1_uA; trainPh2_uA = tr->ph2_uA;
    trainPh1_us = tr->ph1_us; trainPh2_us = tr->ph2_us;
    trainIpg_us = tr->ipg_us;
    trainStartUs = micros();
    trainStopUs = trainStartUs + tr->train_us;
    trainRunning = true;
    trainTimer.begin(trainISR, trainPeriodUs);
  }
}
void startSlotFromTrigger1() {
  int s = triggerSlot[1];
  if (s < 0 || s >= SLOT_COUNT) return;
  if (waveRunning || trainRunning || IT0_running || IT1_running) return;
  if (slots[s].type == ST_EMPTY) return;
  if (slots[s].type == ST_SQUARE) return;
  armedSlot = s;
  // delegate
  startSlotFromTrigger0();
}

// ---------------- DEF handlers --------------------------------
static void def_square(int slot, uint8_t chMask, uint8_t mode, int32_t amp, uint32_t width_us) {
  if (slot < 0 || slot >= SLOT_COUNT) { Serial.println("ERR DEF code=RANGE msg=\"slot out of range\""); return; }
  if (chMask == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"ch invalid\""); return; }
  if (width_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"width_us must be >0\""); return; }
  slots[slot].type = ST_SQUARE;
  slots[slot].u.sq.chMask = chMask;
  slots[slot].u.sq.mode = mode;
  slots[slot].u.sq.amp = amp;
  slots[slot].u.sq.width_us = width_us;
  Serial.print("OK DEF SQUARE slot="); Serial.println(slot);
  print_slot_details(slot);
}

static void def_gauss(int slot, uint8_t chMask, uint8_t mode,
                      uint32_t dur_us, uint32_t dt_us,
                      int32_t amp, int32_t vo, uint32_t sigma_us) {
  if (slot < 0 || slot >= SLOT_COUNT) { Serial.println("ERR DEF code=RANGE msg=\"slot out of range\""); return; }
  if (chMask == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"ch invalid\""); return; }
  if (dur_us == 0 || dt_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"dur/dt must be >0\""); return; }
  uint32_t N = (dur_us / dt_us) + 1;
  if (N < 2) { Serial.println("ERR DEF code=BAD_ARG msg=\"N too small\""); return; }
  if (N > (uint32_t)GAUSS_NMAX) {
    Serial.print("ERR DEF code=LIMIT msg=\"N exceeds max\" N="); Serial.print(N);
    Serial.print(" Nmax="); Serial.println(GAUSS_NMAX);
    return;
  }
  if (sigma_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"sigma_us must be >0\""); return; }

  GaussSpec* gs = &slots[slot].u.gs;
  gs->chMask = chMask;
  gs->mode = mode;
  gs->dur_us = dur_us;
  gs->dt_us = dt_us;
  gs->amp = amp;
  gs->vo = vo;
  gs->sigma_us = sigma_us;
  gs->N = (uint16_t)N;

  // CRC over parameters
  uint32_t crc = 0;
  crc = crc32_update(crc, (const uint8_t*)&gs->chMask, sizeof(gs->chMask));
  crc = crc32_update(crc, (const uint8_t*)&gs->mode, sizeof(gs->mode));
  crc = crc32_update(crc, (const uint8_t*)&gs->dur_us, sizeof(gs->dur_us));
  crc = crc32_update(crc, (const uint8_t*)&gs->dt_us, sizeof(gs->dt_us));
  crc = crc32_update(crc, (const uint8_t*)&gs->amp, sizeof(gs->amp));
  crc = crc32_update(crc, (const uint8_t*)&gs->vo, sizeof(gs->vo));
  crc = crc32_update(crc, (const uint8_t*)&gs->sigma_us, sizeof(gs->sigma_us));
  crc = crc32_update(crc, (const uint8_t*)&gs->N, sizeof(gs->N));
  gs->crc32 = crc;

  slots[slot].type = ST_GAUSS;
  Serial.print("OK DEF GAUSS slot="); Serial.print(slot);
  Serial.print(" N="); Serial.print(gs->N);
  Serial.print(" dt_us="); Serial.print(gs->dt_us);
  Serial.print(" dur_us="); Serial.print(gs->dur_us);
  Serial.print(" sigma_us="); Serial.print(gs->sigma_us);
  Serial.print(" crc="); Serial.println(gs->crc32, HEX);
}

static void def_train(int slot, uint8_t chMask,
                      uint32_t freq_hz, uint32_t train_us,
                      int32_t ph1_uA, uint32_t ph1_us,
                      int32_t ph2_uA, uint32_t ph2_us,
                      uint32_t ipg_us) {
  if (slot < 0 || slot >= SLOT_COUNT) { Serial.println("ERR DEF code=RANGE msg=\"slot out of range\""); return; }
  if (chMask == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"ch invalid\""); return; }
  if (freq_hz == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"freq_hz must be >0\""); return; }
  uint32_t period_us = (uint32_t)(1000000UL / freq_hz);
  uint32_t pulse_us = ph1_us + ipg_us + ph2_us;
  if (pulse_us >= period_us) { Serial.println("ERR DEF code=LIMIT msg=\"pulse width exceeds period\""); return; }
  if (train_us < period_us) { Serial.println("ERR DEF code=BAD_ARG msg=\"train too short\""); return; }

  slots[slot].type = ST_TRAIN;
  TrainSpec* tr = &slots[slot].u.tr;
  tr->chMask = chMask;
  tr->period_us = period_us;
  tr->train_us = train_us;
  tr->ph1_uA = ph1_uA;
  tr->ph1_us = ph1_us;
  tr->ph2_uA = ph2_uA;
  tr->ph2_us = ph2_us;
  tr->ipg_us = ipg_us;

  Serial.print("OK DEF TRAIN slot="); Serial.println(slot);
  print_slot_details(slot);
}

// ---------------- RUN handler ---------------------------------
static void run_armed() {
  if (armedSlot < 0 || armedSlot >= SLOT_COUNT) { Serial.println("ERR RUN code=NOARM msg=\"no slot armed\""); return; }
  Slot& s = slots[armedSlot];
  if (s.type == ST_EMPTY) { Serial.println("ERR RUN code=EMPTY msg=\"armed slot empty\""); return; }

  if (waveRunning || trainRunning || IT0_running || IT1_running) {
    Serial.println("ERR RUN code=BUSY msg=\"device busy; STOP first\"");
    return;
  }

  groundAllOutputs();

  if (s.type == ST_SQUARE) {
    SquareSpec* q = &s.u.sq;
    if (q->chMask & 0x1) Stimjim.setOutputMode(0, q->mode);
    if (q->chMask & 0x2) Stimjim.setOutputMode(1, q->mode);

    if (q->mode == 0) {
      int16_t d0 = (int16_t)((double)q->amp / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[0]);
      int16_t d1 = (int16_t)((double)q->amp / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[1]);
      if ((q->chMask & 0x1) && (q->chMask & 0x2)) Stimjim.writeToDacs(d0, d1);
      else if (q->chMask & 0x1) Stimjim.writeToDac(0, d0);
      else if (q->chMask & 0x2) Stimjim.writeToDac(1, d1);
    } else {
      int16_t d0 = (int16_t)((double)q->amp / MICROAMPS_PER_DAC + Stimjim.currentOffsets[0]);
      int16_t d1 = (int16_t)((double)q->amp / MICROAMPS_PER_DAC + Stimjim.currentOffsets[1]);
      if ((q->chMask & 0x1) && (q->chMask & 0x2)) Stimjim.writeToDacs(d0, d1);
      else if (q->chMask & 0x1) Stimjim.writeToDac(0, d0);
      else if (q->chMask & 0x2) Stimjim.writeToDac(1, d1);
    }
    delayMicroseconds(q->width_us);
    groundAllOutputs();
    Serial.println("OK RUN done=1");
    return;
  }

  if (s.type == ST_GAUSS) {
    // Gaussian table should already be computed at ARM; verify
    if (gauss_N_armed == 0 || gauss_dt_us_armed == 0) {
      Serial.println("ERR RUN code=NOTARMED msg=\"ARM the GAUSS slot first\"");
      return;
    }
    if (gauss_chMask_armed & 0x1) Stimjim.setOutputMode(0, gauss_mode_armed);
    if (gauss_chMask_armed & 0x2) Stimjim.setOutputMode(1, gauss_mode_armed);

    waveIdx = 0;
    waveRunning = true;
    if (!waveTimer.begin(waveISR, gauss_dt_us_armed)) {
      waveRunning = false;
      groundAllOutputs();
      Serial.println("ERR RUN code=TIMER msg=\"waveTimer begin failed\"");
      return;
    }
    Serial.print("OK RUN GAUSS N="); Serial.print(gauss_N_armed);
    Serial.print(" dt_us="); Serial.println(gauss_dt_us_armed);
    return;
  }

  if (s.type == ST_TRAIN) {
    TrainSpec* tr = &s.u.tr;
    trainChMask = tr->chMask;
    trainPeriodUs = tr->period_us;
    trainPh1_uA = tr->ph1_uA; trainPh2_uA = tr->ph2_uA;
    trainPh1_us = tr->ph1_us; trainPh2_us = tr->ph2_us;
    trainIpg_us = tr->ipg_us;

    trainStartUs = micros();
    trainStopUs = trainStartUs + tr->train_us;
    trainRunning = true;

    if (!trainTimer.begin(trainISR, trainPeriodUs)) {
      trainRunning = false;
      groundAllOutputs();
      Serial.println("ERR RUN code=TIMER msg=\"trainTimer begin failed\"");
      return;
    }
    Serial.print("OK RUN TRAIN period_us="); Serial.print(trainPeriodUs);
    Serial.print(" train_us="); Serial.println(tr->train_us);
    return;
  }

  Serial.println("ERR RUN code=TYPE msg=\"unknown type\"");
}

// ---------------- Setup ---------------------------------------
void setup() {
  Serial.begin(256000);
  delay(100);
  Stimjim.begin();

  pinMode(LED0, OUTPUT);
  pinMode(LED1, OUTPUT);
  digitalWriteFast(LED0, LOW);
  digitalWriteFast(LED1, LOW);

  // IN0/IN1 BNC trigger inputs
  pinMode(IN0, INPUT);
  pinMode(IN1, INPUT);
  attachInterrupt(IN0, startIT0ViaInputTrigger, RISING);
  attachInterrupt(IN1, startIT1ViaInputTrigger, RISING);

  for (int i = 0; i < PT_ARRAY_LENGTH; i++) {
    PTs[i].mode[0] = 3; PTs[i].mode[1] = 3;
    PTs[i].period = 1000;
    PTs[i].duration = 0;
    PTs[i].nStages = 0;
  }
  for (int i = 0; i < SLOT_COUNT; i++) slots[i].type = ST_EMPTY;

  triggerTargetPTs[0] = -1;
  triggerTargetPTs[1] = -1;

  // Measure offsets via StimJim API in your provided library
  Stimjim.getAdcOffsets();
  Stimjim.getCurrentOffsets();
  Stimjim.getVoltageOffsets();

  Serial.println("OK stimjimPulser_cli_teensy35 RAM-safe ready");
}

// ---------------- Main loop + command parsing -----------------
void loop() {
  if (Serial.available() <= 0) return;

  Serial.readBytes(comBuf + bytesRecvd, 1);
  bytesRecvd++;

  if (bytesRecvd >= (int)sizeof(comBuf) - 1) {
    bytesRecvd = 0;
    Serial.println("ERR code=BUF msg=\"command too long\"");
    return;
  }

  if (comBuf[bytesRecvd - 1] != '\n') return;

  comBuf[bytesRecvd] = 0;
  bytesRecvd = 0;

  char* line = comBuf;
  while (*line == ' ' || *line == '\t') line++;

  char lineCopy[1000];
  strncpy(lineCopy, line, sizeof(lineCopy)-1);
  lineCopy[sizeof(lineCopy)-1] = 0;

  char* toks[64];
  int nt = tokenize(lineCopy, toks, 64);
  if (nt <= 0) return;

  // -------- New CLI commands --------
  if (streq(toks[0], "LIST")) {
    Serial.println("OK LIST");
    for (int i = 0; i < SLOT_COUNT; i++) print_slot_brief(i);
    return;
  }
  if (streq(toks[0], "SHOW") && nt >= 2) {
    int slot = atoi(toks[1]);
    print_slot_details(slot);
    return;
  }
  if (streq(toks[0], "ARM") && nt >= 2) {
    int slot = atoi(toks[1]);
    if (slot < 0 || slot >= SLOT_COUNT) { Serial.println("ERR ARM code=RANGE msg=\"slot out of range\""); return; }
    if (slots[slot].type == ST_EMPTY) { Serial.println("ERR ARM code=EMPTY msg=\"slot empty\""); return; }

    // If GAUSS: compute waveform table into shared buffer NOW
    if (slots[slot].type == ST_GAUSS) {
      if (!arm_gauss_compute(&slots[slot].u.gs)) {
        Serial.println("ERR ARM code=COMPUTE msg=\"failed to compute gaussian table\"");
        return;
      }
    } else {
      // Clear armed gaussian state if arming non-gaussian
      gauss_N_armed = 0;
      gauss_dt_us_armed = 0;
      gauss_chMask_armed = 0;
      gauss_mode_armed = 0;
    }

    armedSlot = slot;
    print_armed();
    return;
  }
  if (streq(toks[0], "RUN")) {
    run_armed();
    return;
  }
  if (streq(toks[0], "STOP")) {
    stopAllAndGround();
    Serial.println("OK STOP");
    return;
  }

  if (streq(toks[0], "TRIG")) {
    // TRIG in=0 edge=RISE slot=#
    int in = -1; int edge = RISING; int slot = -1;
    for (int i = 1; i < nt; i++) {
      const char* k; const char* v;
      if (!split_kv(toks[i], &k, &v)) continue;
      if (strncmp(k,"in=",3)==0) in = atoi(v);
      else if (strncmp(k,"edge=",5)==0) parse_edge(v, &edge);
      else if (strncmp(k,"slot=",5)==0) slot = atoi(v);
    }
    if (in < 0 || in > 1) { Serial.println("ERR TRIG code=BAD_ARG msg=\"in must be 0 or 1\""); return; }
    if (slot < 0 || slot >= SLOT_COUNT) { Serial.println("ERR TRIG code=RANGE msg=\"slot out of range\""); return; }
    if (slots[slot].type == ST_EMPTY) { Serial.println("ERR TRIG code=EMPTY msg=\"slot empty\""); return; }
    if (slots[slot].type == ST_SQUARE) { Serial.println("ERR TRIG code=TYPE msg=\"SQUARE not supported via trigger\""); return; }

    triggerSlot[in] = slot;
    if (in == 0) attachInterrupt(IN0, startSlotFromTrigger0, edge);
    else attachInterrupt(IN1, startSlotFromTrigger1, edge);

    Serial.print("OK TRIG in="); Serial.print(in);
    Serial.print(" edge="); Serial.print(edge==RISING?"RISE":"FALL");
    Serial.print(" slot="); Serial.println(slot);
    return;
  }

  if (streq(toks[0], "TRIGOFF")) {
    int in = -1;
    for (int i = 1; i < nt; i++) if (strncmp(toks[i],"in=",3)==0) in = atoi(toks[i]+3);
    if (in < 0 || in > 1) { Serial.println("ERR TRIGOFF code=BAD_ARG msg=\"in must be 0 or 1\""); return; }
    triggerSlot[in] = -1;
    if (in == 0) attachInterrupt(IN0, startIT0ViaInputTrigger, RISING);
    else attachInterrupt(IN1, startIT1ViaInputTrigger, RISING);
    Serial.print("OK TRIGOFF in="); Serial.println(in);
    return;
  }

  if (streq(toks[0], "DEF") && nt >= 2) {
    const char* type = toks[1];
    int slot = -1;
    uint8_t chMask = 0;
    uint8_t mode = 0;

    // square
    int32_t amp_mV=0, amp_uA=0;
    uint32_t width_us=0;

    // gauss
    uint32_t dur_ms=0, dt_ms=0, sigma_ms=0;
    int32_t vo_mV=0, vo_uA=0;

    // train
    uint32_t freq_hz=0, train_ms=0;
    int32_t ph1_uA=0, ph2_uA=0;
    uint32_t ph1_us=0, ph2_us=0, ipg_us=0;

    for (int i = 2; i < nt; i++) {
      const char* k; const char* v;
      if (!split_kv(toks[i], &k, &v)) continue;

      if (strncmp(k,"slot=",5)==0) slot = atoi(v);
      else if (strncmp(k,"ch=",3)==0) chMask = parse_chmask(v);
      else if (strncmp(k,"mode=",5)==0) parse_mode_vi(v, &mode);

      else if (strncmp(k,"amp_mV=",7)==0) parse_int32(v, &amp_mV);
      else if (strncmp(k,"amp_uA=",7)==0) parse_int32(v, &amp_uA);
      else if (strncmp(k,"width_us=",9)==0) parse_uint32(v, &width_us);

      else if (strncmp(k,"dur_ms=",7)==0) parse_uint32(v, &dur_ms);
      else if (strncmp(k,"dt_ms=",6)==0) parse_uint32(v, &dt_ms);
      else if (strncmp(k,"sigma_ms=",9)==0) parse_uint32(v, &sigma_ms);
      else if (strncmp(k,"vo_mV=",6)==0) parse_int32(v, &vo_mV);
      else if (strncmp(k,"vo_uA=",6)==0) parse_int32(v, &vo_uA);

      else if (strncmp(k,"freq_hz=",8)==0) parse_uint32(v, &freq_hz);
      else if (strncmp(k,"train_ms=",9)==0) parse_uint32(v, &train_ms);
      else if (strncmp(k,"ph1_uA=",7)==0) parse_int32(v, &ph1_uA);
      else if (strncmp(k,"ph2_uA=",7)==0) parse_int32(v, &ph2_uA);
      else if (strncmp(k,"ph1_us=",7)==0) parse_uint32(v, &ph1_us);
      else if (strncmp(k,"ph2_us=",7)==0) parse_uint32(v, &ph2_us);
      else if (strncmp(k,"ipg_us=",7)==0) parse_uint32(v, &ipg_us);
    }

    if (slot < 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"slot required\""); return; }
    if (chMask == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"ch required\""); return; }

    if (streq(type, "SQUARE")) {
      int32_t amp = (mode==0) ? amp_mV : amp_uA;
      if (mode==0 && amp_mV==0 && amp_uA!=0) { Serial.println("ERR DEF code=BAD_ARG msg=\"use amp_mV for mode=V\""); return; }
      if (mode==1 && amp_uA==0 && amp_mV!=0) { Serial.println("ERR DEF code=BAD_ARG msg=\"use amp_uA for mode=I\""); return; }
      def_square(slot, chMask, mode, amp, width_us);
      return;
    }

    if (streq(type, "GAUSS")) {
      if (dur_ms == 0 || dt_ms == 0 || sigma_ms == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"dur_ms, dt_ms, sigma_ms required\""); return; }
      int32_t amp = (mode==0) ? amp_mV : amp_uA;
      int32_t vo  = (mode==0) ? vo_mV  : vo_uA;
      if (mode==0 && amp_mV==0 && amp_uA!=0) { Serial.println("ERR DEF code=BAD_ARG msg=\"use amp_mV for mode=V\""); return; }
      if (mode==1 && amp_uA==0 && amp_mV!=0) { Serial.println("ERR DEF code=BAD_ARG msg=\"use amp_uA for mode=I\""); return; }
      def_gauss(slot, chMask, mode,
                dur_ms*1000UL, dt_ms*1000UL,
                amp, vo, sigma_ms*1000UL);
      return;
    }

    if (streq(type, "TRAIN")) {
      mode = 1; // enforced
      if (freq_hz == 0 || train_ms == 0 || ph1_us == 0 || ph2_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"freq_hz, train_ms, ph1_us, ph2_us required\""); return; }
      def_train(slot, chMask,
                freq_hz, train_ms*1000UL,
                ph1_uA, ph1_us, ph2_uA, ph2_us, ipg_us);
      return;
    }

    Serial.println("ERR DEF code=BAD_ARG msg=\"unknown type\"");
    return;
  }

  // -------- Legacy commands (minimal) --------
  if (line[0] == 'B') { Stimjim.getAdcOffsets(); Serial.println("OK B"); return; }
  if (line[0] == 'C') { Stimjim.getCurrentOffsets(); Stimjim.getVoltageOffsets(); Serial.println("OK C"); return; }
  if (line[0] == 'D') {
    Serial.print("ADC offsets: "); Serial.print(Stimjim.adcOffset10[0]); Serial.print(", "); Serial.println(Stimjim.adcOffset10[1]);
    Serial.print("V offsets: "); Serial.print(Stimjim.voltageOffsets[0]); Serial.print(", "); Serial.println(Stimjim.voltageOffsets[1]);
    Serial.print("I offsets: "); Serial.print(Stimjim.currentOffsets[0]); Serial.print(", "); Serial.println(Stimjim.currentOffsets[1]);
    Serial.println("OK D");
    return;
  }
  if (line[0] == 'M') {
    int ch = line[1] - '0';
    int mode = atoi(strchr(line, ',') + 1);
    Stimjim.setOutputMode(ch, mode);
    Serial.println("OK M");
    return;
  }
  if (line[0] == 'R') {
    int in = line[1] - '0';
    int ptIndex = atoi(strchr(line, ',') + 1);
    triggerTargetPTs[in] = ptIndex;
    Serial.println("OK R");
    return;
  }

  Serial.println("ERR code=UNKNOWN msg=\"unrecognized command\"");
}
