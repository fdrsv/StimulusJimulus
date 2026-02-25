/*
  StimJim ParametricPulser (Teensy 3.5) — vNext
  ------------------------------------------------
  Goals implemented:
   0) Boot banner + HELP command
   1) EEPROM persistence of slot definitions across reboot (DISARMED on boot)
   2) LED blink while stimulation active (per channel)
   3) Unit-aware CLI: time values require suffix {us|ms|s}; amplitudes require units {mV|V|uA|mA}
   4) TRAIN is a wrapper: TRAIN slot references a base WAVE slot + period + duration or count
   5) Single robust train engine for all wave types (SQUARE + GAUSS) using timers (no blocking in ISRs)
   6) LIST prints FILLED slots only, with arguments
   + Y/N confirmation for ERASE and DEF overwrite

  Commands (type HELP):
    HELP
    LIST
    SHOW <slot>
    DEF WAVE  slot=<0..99> type=<SQUARE|GAUSS> ch=<0|1|01|both> mode=<V|I> ...
    DEF TRAIN slot=<0..99> base=<waveSlot> period=<time|Hz> (dur=<time> | count=<n>)
    ARM <slot>
    RUN
    STOP
    SAVE
    LOAD
    ERASE slot=<n> | ERASE ALL
    TRIG in=<0|1> edge=<RISE|FALL> action=<ARM|RUN> slot=<n>
    TRIGOFF in=<0|1>

  Notes:
    - Only ONE stimulation can run at a time (global busy gate).
    - GAUSS tables are computed into a single shared buffer when arming (or when arming a TRAIN whose base is GAUSS).
    - EEPROM save stores only parameters (not sample tables). On boot: LOAD then DISARM.
*/

#include <Stimjim.h>
#include <EEPROM.h>
#include <math.h>
#include <string.h>

// ---------- Hardware pins ----------
#ifndef LED0
#define LED0 13
#endif
#ifndef LED1
#define LED1 14
#endif

#ifndef IN0
#define IN0 2
#endif
#ifndef IN1
#define IN1 3
#endif

// ---------- Constants ----------
static const int SLOT_COUNT = 100;

// Shared Gaussian buffer (RAM)
static const uint16_t GAUSS_NMAX = 4096;
static int16_t gauss_dac0[GAUSS_NMAX];
static int16_t gauss_dac1[GAUSS_NMAX];

// ---------- Slot model ----------
enum StimType : uint8_t { ST_EMPTY=0, ST_WAVE_SQUARE=1, ST_WAVE_GAUSS=2, ST_TRAIN=3 };

struct WaveSquare {
  uint8_t chMask;    // bit0 ch0, bit1 ch1
  uint8_t mode;      // 0 V, 1 I
  int32_t amp;       // mV if V, uA if I
  uint32_t width_us;
};

struct WaveGauss {
  uint8_t chMask;
  uint8_t mode;      // 0 V, 1 I
  uint32_t dur_us;
  uint32_t dt_us;
  int32_t amp;       // mV or uA
  int32_t vo;        // mV or uA
  uint32_t sigma_us;
  uint16_t N;        // derived
  uint32_t crc32;    // params crc
};

struct TrainSpec {
  uint8_t baseSlot;   // must reference ST_WAVE_*
  uint32_t period_us;
  uint32_t dur_us;    // if count==0, use dur_us termination
  uint32_t count;     // if >0, count-based termination
};

struct Slot {
  StimType type;
  union {
    WaveSquare sq;
    WaveGauss  gs;
    TrainSpec  tr;
  } u;
};

static Slot slots[SLOT_COUNT];

// ---------- Armed/Running state ----------
static int armedSlot = -1;

// Prepared wave runtime parameters
static volatile bool eventRunning = false; // a single waveform event is currently playing
static volatile uint8_t eventChMask = 0;   // channels involved in current event (for LED)
static volatile uint8_t eventMode = 0;     // 0 V, 1 I

// For GAUSS playback
static volatile bool gaussArmed = false;
static volatile uint16_t gaussN = 0;
static volatile uint32_t gaussDtUs = 0;
static volatile uint8_t gaussChMask = 0;
static volatile uint8_t gaussMode = 0;
static volatile uint16_t gaussIdx = 0;
static IntervalTimer gaussTimer;

// For timer-based SQUARE playback
static IntervalTimer squareEndTimer;
static volatile bool squarePendingEnd = false;
static volatile uint8_t squareChMask = 0;
static volatile uint8_t squareMode = 0;

// For TRAIN scheduler
static IntervalTimer trainTimer;
static volatile bool trainRunning = false;
static volatile uint32_t trainStartUs = 0;
static volatile uint32_t trainStopUs  = 0;
static volatile uint32_t trainRemaining = 0; // if count-based
static volatile uint32_t trainPeriodUs = 0;
static volatile uint8_t  trainBaseSlot = 0;
static volatile bool     trainCountMode = false;

// Trigger mapping
struct TriggerMap {
  bool enabled;
  uint8_t in;         // 0 or 1
  int edge;           // RISING/FALLING
  uint8_t action;     // 0=ARM, 1=RUN
  int slot;           // slot index
};
static volatile TriggerMap trig0 = {false,0,RISING,1,-1};
static volatile TriggerMap trig1 = {false,1,RISING,1,-1};

// ---------- LED blink service ----------
static bool led0_active = false;
static bool led1_active = false;
static uint32_t ledLastToggleMs = 0;
static const uint32_t LED_BLINK_MS = 125; // 8 Hz
static bool ledPhase = false;

// ---------- Serial line buffer ----------
static char lineBuf[512];
static int  lineLen = 0;

// ---------- CRC32 ----------
static uint32_t crc32_update(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  while (len--) {
    crc ^= *data++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320UL & (-(int)(crc & 1)));
  }
  return ~crc;
}

// ---------- EEPROM persistence ----------
static const uint32_t EEPROM_MAGIC = 0x5050534A; // 'JSPP'
static const uint16_t EEPROM_VERSION = 1;
static const int EEPROM_BASE = 0;

struct EepromHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t slotCount;
  uint32_t tableCrc;
  uint32_t bytes;
  uint8_t  valid;     // 0xA5 if valid
  uint8_t  reserved[7];
};

static uint32_t compute_table_crc(const Slot* s) {
  uint32_t crc = 0;
  crc = crc32_update(crc, (const uint8_t*)&EEPROM_VERSION, sizeof(EEPROM_VERSION));
  for (int i = 0; i < SLOT_COUNT; i++) {
    crc = crc32_update(crc, (const uint8_t*)&s[i].type, sizeof(s[i].type));
    crc = crc32_update(crc, (const uint8_t*)&s[i].u, sizeof(s[i].u));
  }
  return crc;
}

static void slots_clear_all() {
  for (int i = 0; i < SLOT_COUNT; i++) slots[i].type = ST_EMPTY;
}

static void eeprom_save() {
  EepromHeader hdr;
  hdr.magic = EEPROM_MAGIC;
  hdr.version = EEPROM_VERSION;
  hdr.slotCount = SLOT_COUNT;
  hdr.valid = 0; // invalid until done
  hdr.bytes = sizeof(Slot) * SLOT_COUNT;
  hdr.tableCrc = compute_table_crc(slots);
  memset(hdr.reserved, 0, sizeof(hdr.reserved));

  EEPROM.put(EEPROM_BASE, hdr); // header invalid

  int payloadOff = EEPROM_BASE + (int)sizeof(EepromHeader);
  for (int i = 0; i < SLOT_COUNT; i++) {
    EEPROM.put(payloadOff + i*(int)sizeof(Slot), slots[i]);
  }

  hdr.valid = 0xA5;
  EEPROM.put(EEPROM_BASE, hdr); // header valid

  Serial.print("OK SAVE crc=");
  Serial.println(hdr.tableCrc, HEX);
}

static void eeprom_load(bool quiet=false) {
  EepromHeader hdr;
  EEPROM.get(EEPROM_BASE, hdr);
  if (hdr.magic != EEPROM_MAGIC || hdr.version != EEPROM_VERSION || hdr.slotCount != SLOT_COUNT || hdr.valid != 0xA5) {
    slots_clear_all();
    if (!quiet) Serial.println("WARN LOAD msg=\"no valid EEPROM table; slots cleared\"");
    return;
  }
  int payloadOff = EEPROM_BASE + (int)sizeof(EepromHeader);
  for (int i = 0; i < SLOT_COUNT; i++) {
    EEPROM.get(payloadOff + i*(int)sizeof(Slot), slots[i]);
  }
  uint32_t crc = compute_table_crc(slots);
  if (crc != hdr.tableCrc) {
    slots_clear_all();
    if (!quiet) {
      Serial.print("WARN LOAD msg=\"CRC mismatch; slots cleared\" stored=");
      Serial.print(hdr.tableCrc, HEX);
      Serial.print(" computed=");
      Serial.println(crc, HEX);
    }
    return;
  }
  if (!quiet) {
    Serial.print("OK LOAD crc=");
    Serial.println(crc, HEX);
  }
}

// ---------- Safety: stop + ground ----------
static inline void set_led_active_from_chmask(uint8_t m, bool active) {
  if (m & 0x1) led0_active = active;
  if (m & 0x2) led1_active = active;
  if (!active) { digitalWriteFast(LED0, LOW); digitalWriteFast(LED1, LOW); }
}

static inline void groundAllOutputs() {
  Stimjim.setOutputMode(0, 3);
  Stimjim.setOutputMode(1, 3);
  Stimjim.writeToDacs((int16_t)Stimjim.voltageOffsets[0], (int16_t)Stimjim.voltageOffsets[1]);
}

static void stop_all() {
  gaussTimer.end();
  squareEndTimer.end();
  trainTimer.end();
  eventRunning = false;
  trainRunning = false;
  squarePendingEnd = false;
  set_led_active_from_chmask(0x3, false);
  groundAllOutputs();
}

// ---------- Parsing helpers ----------
static bool streq(const char* a, const char* b) { return strcmp(a,b)==0; }

static uint8_t parse_chmask(const char* s) {
  if (!s) return 0;
  if (streq(s,"0")) return 0x1;
  if (streq(s,"1")) return 0x2;
  if (streq(s,"01") || streq(s,"10") || streq(s,"both")) return 0x3;
  return 0;
}

static bool parse_mode_vi(const char* s, uint8_t* outMode) {
  if (!s) return false;
  if (streq(s,"V") || streq(s,"v")) { *outMode = 0; return true; }
  if (streq(s,"I") || streq(s,"i")) { *outMode = 1; return true; }
  return false;
}

static bool parse_edge(const char* s, int* outEdge) {
  if (!s) return false;
  if (streq(s,"RISE") || streq(s,"RISING")) { *outEdge = RISING; return true; }
  if (streq(s,"FALL") || streq(s,"FALLING")) { *outEdge = FALLING; return true; }
  return false;
}

static bool parse_action(const char* s, uint8_t* outAction) {
  if (!s) return false;
  if (streq(s,"ARM")) { *outAction = 0; return true; }
  if (streq(s,"RUN")) { *outAction = 1; return true; }
  return false;
}

static bool parse_uint32_dec(const char* s, uint32_t* out) {
  if (!s || !*s) return false;
  char* endp=nullptr;
  unsigned long v = strtoul(s, &endp, 10);
  if (endp==s) return false;
  *out = (uint32_t)v;
  return true;
}

// Time parser: expects suffix us|ms|s (no space). Supports decimals.
static bool parse_time_us(const char* s, uint32_t* out_us) {
  if (!s || !*s) return false;
  size_t n = strlen(s);
  double mult = 0.0;
  if (n >= 2 && strcmp(s + (n-2), "us") == 0) mult = 1.0;
  else if (n >= 2 && strcmp(s + (n-2), "ms") == 0) mult = 1000.0;
  else if (n >= 1 && s[n-1] == 's') mult = 1000000.0;
  else return false;

  char num[32];
  size_t numLen = (mult==1000000.0) ? (n-1) : (n-2);
  if (numLen == 0 || numLen >= sizeof(num)) return false;
  memcpy(num, s, numLen);
  num[numLen] = 0;

  char* endp=nullptr;
  double v = strtod(num, &endp);
  if (endp == num) return false;
  double us = v * mult;
  if (us < 0.0) return false;
  if (us > 4294967295.0) return false;
  *out_us = (uint32_t)llround(us);
  return true;
}

// Frequency parser: supports "60Hz"
static bool parse_freq_hz(const char* s, double* out_hz) {
  if (!s || !*s) return false;
  size_t n = strlen(s);
  if (n < 2 || strcmp(s + (n-2), "Hz") != 0) return false;
  char num[32];
  size_t numLen = n-2;
  if (numLen == 0 || numLen >= sizeof(num)) return false;
  memcpy(num, s, numLen);
  num[numLen] = 0;
  char* endp=nullptr;
  double v = strtod(num, &endp);
  if (endp == num) return false;
  if (v <= 0.0) return false;
  *out_hz = v;
  return true;
}

// Amplitude parser:
//  - voltage: expects "mV" or "V" (returns mV)
//  - current: expects "uA" or "mA" (returns uA)
static bool parse_voltage_mV(const char* s, int32_t* out_mV) {
  if (!s || !*s) return false;
  size_t n=strlen(s);
  double mult=0.0;
  if (n>=2 && strcmp(s+(n-2),"mV")==0) mult=1.0;
  else if (n>=1 && s[n-1]=='V') mult=1000.0;
  else return false;
  size_t numLen = (mult==1000.0) ? (n-1) : (n-2);
  char num[32];
  if (numLen==0 || numLen>=sizeof(num)) return false;
  memcpy(num,s,numLen); num[numLen]=0;
  char* endp=nullptr;
  double v=strtod(num,&endp);
  if (endp==num) return false;
  double mv=v*mult;
  if (mv < -2147483648.0 || mv > 2147483647.0) return false;
  *out_mV=(int32_t)llround(mv);
  return true;
}

static bool parse_current_uA(const char* s, int32_t* out_uA) {
  if (!s || !*s) return false;
  size_t n=strlen(s);
  double mult=0.0;
  if (n>=2 && strcmp(s+(n-2),"uA")==0) mult=1.0;
  else if (n>=2 && strcmp(s+(n-2),"mA")==0) mult=1000.0;
  else return false;
  size_t numLen = n-2;
  char num[32];
  if (numLen==0 || numLen>=sizeof(num)) return false;
  memcpy(num,s,numLen); num[numLen]=0;
  char* endp=nullptr;
  double v=strtod(num,&endp);
  if (endp==num) return false;
  double ua=v*mult;
  if (ua < -2147483648.0 || ua > 2147483647.0) return false;
  *out_uA=(int32_t)llround(ua);
  return true;
}

// Tokenizer
static int tokenize(char* line, char* toks[], int maxToks) {
  int n=0;
  char* p=strtok(line," \t\r\n");
  while(p && n<maxToks){ toks[n++]=p; p=strtok(nullptr," \t\r\n"); }
  return n;
}
static bool split_kv(const char* tok, const char** key, const char** val) {
  const char* eq = strchr(tok,'=');
  if (!eq) return false;
  *key = tok;
  *val = eq+1;
  return true;
}

// ---------- Printing ----------
static const char* chmask_str(uint8_t m) {
  if (m==0x1) return "0";
  if (m==0x2) return "1";
  if (m==0x3) return "01";
  return "?";
}
static const char* mode_str(uint8_t m) { return m ? "I" : "V"; }

static void print_time_compact(uint32_t us) {
  if (us % 1000000UL == 0) { Serial.print(us/1000000UL); Serial.print("s"); return; }
  if (us % 1000UL == 0) { Serial.print(us/1000UL); Serial.print("ms"); return; }
  Serial.print(us); Serial.print("us");
}

static uint32_t crc_gauss_params(const WaveGauss* gs) {
  uint32_t crc=0;
  crc = crc32_update(crc, (const uint8_t*)&gs->chMask, sizeof(gs->chMask));
  crc = crc32_update(crc, (const uint8_t*)&gs->mode, sizeof(gs->mode));
  crc = crc32_update(crc, (const uint8_t*)&gs->dur_us, sizeof(gs->dur_us));
  crc = crc32_update(crc, (const uint8_t*)&gs->dt_us, sizeof(gs->dt_us));
  crc = crc32_update(crc, (const uint8_t*)&gs->amp, sizeof(gs->amp));
  crc = crc32_update(crc, (const uint8_t*)&gs->vo, sizeof(gs->vo));
  crc = crc32_update(crc, (const uint8_t*)&gs->sigma_us, sizeof(gs->sigma_us));
  crc = crc32_update(crc, (const uint8_t*)&gs->N, sizeof(gs->N));
  return crc;
}

static void show_slot(int idx) {
  if (idx < 0 || idx >= SLOT_COUNT) { Serial.println("ERR SHOW code=RANGE msg=\"slot out of range\""); return; }
  Slot& s = slots[idx];
  if (s.type == ST_EMPTY) { Serial.print("OK SHOW slot="); Serial.print(idx); Serial.println(" empty=1"); return; }

  Serial.print("OK SHOW slot="); Serial.print(idx); Serial.print(" ");
  if (s.type == ST_WAVE_SQUARE) {
    Serial.print("WAVE type=SQUARE ch="); Serial.print(chmask_str(s.u.sq.chMask));
    Serial.print(" mode="); Serial.print(mode_str(s.u.sq.mode));
    Serial.print(" amp=");
    if (s.u.sq.mode==0) { Serial.print(s.u.sq.amp); Serial.print("mV"); }
    else { Serial.print(s.u.sq.amp); Serial.print("uA"); }
    Serial.print(" width=");
    print_time_compact(s.u.sq.width_us);
    Serial.println();
  } else if (s.type == ST_WAVE_GAUSS) {
    Serial.print("WAVE type=GAUSS ch="); Serial.print(chmask_str(s.u.gs.chMask));
    Serial.print(" mode="); Serial.print(mode_str(s.u.gs.mode));
    Serial.print(" dur="); print_time_compact(s.u.gs.dur_us);
    Serial.print(" dt=");  print_time_compact(s.u.gs.dt_us);
    Serial.print(" amp=");
    if (s.u.gs.mode==0) { Serial.print(s.u.gs.amp); Serial.print("mV"); Serial.print(" vo="); Serial.print(s.u.gs.vo); Serial.print("mV"); }
    else { Serial.print(s.u.gs.amp); Serial.print("uA"); Serial.print(" vo="); Serial.print(s.u.gs.vo); Serial.print("uA"); }
    Serial.print(" sigma="); print_time_compact(s.u.gs.sigma_us);
    Serial.print(" N="); Serial.print(s.u.gs.N);
    Serial.print(" crc="); Serial.println(s.u.gs.crc32, HEX);
  } else if (s.type == ST_TRAIN) {
    Serial.print("TRAIN base="); Serial.print(s.u.tr.baseSlot);
    Serial.print(" period="); print_time_compact(s.u.tr.period_us);
    if (s.u.tr.count > 0) { Serial.print(" count="); Serial.print(s.u.tr.count); }
    else { Serial.print(" dur="); print_time_compact(s.u.tr.dur_us); }
    Serial.println();
  }
}

static void list_filled() {
  Serial.println("OK LIST");
  for (int i=0;i<SLOT_COUNT;i++){
    if (slots[i].type != ST_EMPTY) show_slot(i);
  }
}

// ---------- Gaussian table ----------
static bool compute_gauss_table(const WaveGauss* gs) {
  if (!gs) return false;
  if (gs->N < 2 || gs->N > GAUSS_NMAX) return false;
  if (gs->dt_us == 0 || gs->dur_us == 0 || gs->sigma_us == 0) return false;

  const double mu = (double)gs->dur_us / 2.0;
  const double sig = (double)gs->sigma_us;
  const double denom = 2.0 * sig * sig;

  for (uint16_t i=0;i<gs->N;i++){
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

  gaussArmed = true;
  gaussN = gs->N;
  gaussDtUs = gs->dt_us;
  gaussChMask = gs->chMask;
  gaussMode = gs->mode;
  return true;
}

// ---------- ARM ----------
static bool arm_slot(int idx, bool quiet=false) {
  if (idx < 0 || idx >= SLOT_COUNT) { if(!quiet) Serial.println("ERR ARM code=RANGE msg=\"slot out of range\""); return false; }
  if (slots[idx].type == ST_EMPTY) { if(!quiet) Serial.println("ERR ARM code=EMPTY msg=\"slot empty\""); return false; }
  if (trainRunning || eventRunning) { if(!quiet) Serial.println("ERR ARM code=BUSY msg=\"device busy; STOP first\""); return false; }

  if (slots[idx].type == ST_TRAIN) {
    uint8_t b = slots[idx].u.tr.baseSlot;
    if (b >= SLOT_COUNT) { if(!quiet) Serial.println("ERR ARM code=BAD_ARG msg=\"base out of range\""); return false; }
    if (slots[b].type != ST_WAVE_SQUARE && slots[b].type != ST_WAVE_GAUSS) { if(!quiet) Serial.println("ERR ARM code=BAD_ARG msg=\"base must be a WAVE slot\""); return false; }
    if (slots[b].type == ST_WAVE_GAUSS) {
      if (!compute_gauss_table(&slots[b].u.gs)) { if(!quiet) Serial.println("ERR ARM code=COMPUTE msg=\"failed to compute gauss\""); return false; }
    } else {
      gaussArmed = false;
    }
  } else if (slots[idx].type == ST_WAVE_GAUSS) {
    if (!compute_gauss_table(&slots[idx].u.gs)) { if(!quiet) Serial.println("ERR ARM code=COMPUTE msg=\"failed to compute gauss\""); return false; }
  } else {
    gaussArmed = false;
  }

  armedSlot = idx;
  if (!quiet) {
    Serial.print("OK ARM slot=");
    Serial.println(armedSlot);
    show_slot(armedSlot);
  }
  return true;
}

// ---------- Event playback ----------
static void event_end_square(); // forward

static void begin_square_event(const WaveSquare* sq) {
  if (sq->chMask & 0x1) Stimjim.setOutputMode(0, sq->mode);
  if (sq->chMask & 0x2) Stimjim.setOutputMode(1, sq->mode);

  if (sq->mode == 0) {
    int16_t d0 = (int16_t)((double)sq->amp / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[0]);
    int16_t d1 = (int16_t)((double)sq->amp / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[1]);
    if ((sq->chMask & 0x1) && (sq->chMask & 0x2)) Stimjim.writeToDacs(d0, d1);
    else if (sq->chMask & 0x1) Stimjim.writeToDac(0, d0);
    else if (sq->chMask & 0x2) Stimjim.writeToDac(1, d1);
  } else {
    int16_t d0 = (int16_t)((double)sq->amp / MICROAMPS_PER_DAC + Stimjim.currentOffsets[0]);
    int16_t d1 = (int16_t)((double)sq->amp / MICROAMPS_PER_DAC + Stimjim.currentOffsets[1]);
    if ((sq->chMask & 0x1) && (sq->chMask & 0x2)) Stimjim.writeToDacs(d0, d1);
    else if (sq->chMask & 0x1) Stimjim.writeToDac(0, d0);
    else if (sq->chMask & 0x2) Stimjim.writeToDac(1, d1);
  }

  squareChMask = sq->chMask;
  squareMode = sq->mode;
  squarePendingEnd = true;
  squareEndTimer.begin(event_end_square, sq->width_us);

  eventRunning = true;
  eventChMask = sq->chMask;
  eventMode = sq->mode;
  set_led_active_from_chmask(eventChMask, true);
}

static void gauss_isr() {
  if (!eventRunning) return;
  uint16_t i = gaussIdx;
  if (i >= gaussN) {
    gaussTimer.end();
    eventRunning = false;
    set_led_active_from_chmask(eventChMask, false);
    groundAllOutputs();
    return;
  }
  if (gaussChMask & 0x1) Stimjim.writeToDac(0, gauss_dac0[i]);
  if (gaussChMask & 0x2) Stimjim.writeToDac(1, gauss_dac1[i]);
  gaussIdx = i + 1;
}

static void begin_gauss_event() {
  if (gaussChMask & 0x1) Stimjim.setOutputMode(0, gaussMode);
  if (gaussChMask & 0x2) Stimjim.setOutputMode(1, gaussMode);
  gaussIdx = 0;
  eventRunning = true;
  eventChMask = gaussChMask;
  eventMode = gaussMode;
  set_led_active_from_chmask(eventChMask, true);
  gaussTimer.begin(gauss_isr, gaussDtUs);
}

static void event_end_square() {
  squareEndTimer.end();
  squarePendingEnd = false;
  eventRunning = false;
  set_led_active_from_chmask(eventChMask, false);
  groundAllOutputs();
}

static bool start_wave_once(uint8_t waveSlot) {
  if (eventRunning) return false;
  if (waveSlot >= SLOT_COUNT) return false;
  Slot& s = slots[waveSlot];
  if (s.type == ST_WAVE_SQUARE) {
    begin_square_event(&s.u.sq);
    return true;
  } else if (s.type == ST_WAVE_GAUSS) {
    if (!gaussArmed) return false;
    begin_gauss_event();
    return true;
  }
  return false;
}

// ---------- Train scheduler ----------
static void train_tick_isr() {
  if (!trainRunning) return;

  if (trainCountMode) {
    if (trainRemaining == 0) {
      trainTimer.end();
      trainRunning = false;
      set_led_active_from_chmask(0x3, false);
      groundAllOutputs();
      return;
    }
  } else {
    uint32_t now = micros();
    if ((int32_t)(now - trainStopUs) >= 0) {
      trainTimer.end();
      trainRunning = false;
      set_led_active_from_chmask(0x3, false);
      groundAllOutputs();
      return;
    }
  }

  if (eventRunning) return; // no overlap
  if (start_wave_once(trainBaseSlot)) {
    if (trainCountMode && trainRemaining > 0) trainRemaining--;
  }
}

// ---------- RUN ----------
static bool run_armed() {
  if (armedSlot < 0 || armedSlot >= SLOT_COUNT) { Serial.println("ERR RUN code=NOARM msg=\"no slot armed\""); return false; }
  if (trainRunning || eventRunning) { Serial.println("ERR RUN code=BUSY msg=\"device busy; STOP first\""); return false; }

  Slot& s = slots[armedSlot];
  if (s.type == ST_WAVE_SQUARE) {
    groundAllOutputs();
    start_wave_once((uint8_t)armedSlot);
    Serial.println("OK RUN type=WAVE");
    return true;
  }
  if (s.type == ST_WAVE_GAUSS) {
    if (!gaussArmed) { Serial.println("ERR RUN code=NOTARMED msg=\"ARM GAUSS slot first\""); return false; }
    groundAllOutputs();
    start_wave_once((uint8_t)armedSlot);
    Serial.println("OK RUN type=WAVE");
    return true;
  }
  if (s.type == ST_TRAIN) {
    uint8_t base = s.u.tr.baseSlot;
    if (base >= SLOT_COUNT) { Serial.println("ERR RUN code=BAD_ARG msg=\"base out of range\""); return false; }
    if (slots[base].type == ST_WAVE_GAUSS && !gaussArmed) { Serial.println("ERR RUN code=NOTARMED msg=\"ARM train slot first\""); return false; }

    groundAllOutputs();
    trainBaseSlot = base;
    trainPeriodUs = s.u.tr.period_us;
    trainCountMode = (s.u.tr.count > 0);
    trainRemaining = s.u.tr.count;
    trainStartUs = micros();
    trainStopUs = trainStartUs + s.u.tr.dur_us;
    trainRunning = true;

    uint8_t cm = 0;
    if (slots[base].type == ST_WAVE_SQUARE) cm = slots[base].u.sq.chMask;
    else if (slots[base].type == ST_WAVE_GAUSS) cm = slots[base].u.gs.chMask;
    set_led_active_from_chmask(cm, true);

    trainTimer.begin(train_tick_isr, trainPeriodUs);
    Serial.println("OK RUN type=TRAIN");
    return true;
  }

  Serial.println("ERR RUN code=TYPE msg=\"armed slot invalid\"");
  return false;
}

// ---------- Confirmation system ----------
enum PendingKind : uint8_t { PEND_NONE=0, PEND_ERASE_SLOT=1, PEND_ERASE_ALL=2, PEND_OVERWRITE=3 };
static volatile PendingKind pendingKind = PEND_NONE;
static int pendingSlotIndex = -1;
static Slot pendingSlotValue;

static void prompt_confirm(const char* what) {
  Serial.print("CONFIRM ");
  Serial.print(what);
  Serial.println(" (Y/N)");
}
static void pending_clear() { pendingKind = PEND_NONE; pendingSlotIndex = -1; }

static void apply_pending_yes() {
  if (pendingKind == PEND_ERASE_SLOT) {
    int s = pendingSlotIndex;
    if (s >= 0 && s < SLOT_COUNT) {
      slots[s].type = ST_EMPTY;
      if (armedSlot == s) { armedSlot = -1; gaussArmed=false; }
      Serial.print("OK ERASE slot="); Serial.println(s);
    } else Serial.println("ERR ERASE code=RANGE msg=\"slot out of range\"");
  } else if (pendingKind == PEND_ERASE_ALL) {
    slots_clear_all();
    armedSlot = -1; gaussArmed=false;
    Serial.println("OK ERASE all=1");
  } else if (pendingKind == PEND_OVERWRITE) {
    int s = pendingSlotIndex;
    if (s >= 0 && s < SLOT_COUNT) {
      slots[s] = pendingSlotValue;
      Serial.print("OK DEF slot="); Serial.println(s);
      show_slot(s);
    } else Serial.println("ERR DEF code=RANGE msg=\"slot out of range\"");
  }
  pending_clear();
}
static void apply_pending_no() { Serial.println("OK CANCEL"); pending_clear(); }

static bool slot_needs_overwrite_confirm(int slot) {
  return (slot >=0 && slot < SLOT_COUNT && slots[slot].type != ST_EMPTY);
}

// ---------- DEF helpers ----------
static void def_wave_square(int slot, uint8_t chMask, uint8_t mode, int32_t amp, uint32_t width_us) {
  Slot s; s.type = ST_WAVE_SQUARE;
  s.u.sq.chMask = chMask;
  s.u.sq.mode = mode;
  s.u.sq.amp = amp;
  s.u.sq.width_us = width_us;

  if (slot_needs_overwrite_confirm(slot)) {
    pendingKind = PEND_OVERWRITE; pendingSlotIndex = slot; pendingSlotValue = s;
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  Serial.print("OK DEF slot="); Serial.println(slot);
  show_slot(slot);
}

static void def_wave_gauss(int slot, uint8_t chMask, uint8_t mode,
                           uint32_t dur_us, uint32_t dt_us,
                           int32_t amp, int32_t vo, uint32_t sigma_us) {
  uint32_t N32 = (dur_us / dt_us) + 1;
  if (N32 < 2 || N32 > GAUSS_NMAX) {
    Serial.print("ERR DEF code=LIMIT msg=\"N out of range\" N=");
    Serial.print(N32);
    Serial.print(" Nmax=");
    Serial.println(GAUSS_NMAX);
    return;
  }
  Slot s; s.type = ST_WAVE_GAUSS;
  s.u.gs.chMask = chMask;
  s.u.gs.mode = mode;
  s.u.gs.dur_us = dur_us;
  s.u.gs.dt_us  = dt_us;
  s.u.gs.amp = amp;
  s.u.gs.vo  = vo;
  s.u.gs.sigma_us = sigma_us;
  s.u.gs.N = (uint16_t)N32;
  s.u.gs.crc32 = crc_gauss_params(&s.u.gs);

  if (slot_needs_overwrite_confirm(slot)) {
    pendingKind = PEND_OVERWRITE; pendingSlotIndex = slot; pendingSlotValue = s;
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  Serial.print("OK DEF slot="); Serial.println(slot);
  show_slot(slot);
}

static void def_train(int slot, uint8_t baseSlot, uint32_t period_us, uint32_t dur_us, uint32_t count) {
  if (baseSlot >= SLOT_COUNT) { Serial.println("ERR DEF code=BAD_ARG msg=\"base out of range\""); return; }
  if (!(slots[baseSlot].type == ST_WAVE_SQUARE || slots[baseSlot].type == ST_WAVE_GAUSS)) {
    Serial.println("ERR DEF code=BAD_ARG msg=\"base must reference a defined WAVE slot\"");
    return;
  }
  if (period_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"period required\""); return; }
  if (count == 0 && dur_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"dur or count required\""); return; }

  Slot s; s.type = ST_TRAIN;
  s.u.tr.baseSlot = baseSlot;
  s.u.tr.period_us = period_us;
  s.u.tr.dur_us = dur_us;
  s.u.tr.count = count;

  if (slot_needs_overwrite_confirm(slot)) {
    pendingKind = PEND_OVERWRITE; pendingSlotIndex = slot; pendingSlotValue = s;
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  Serial.print("OK DEF slot="); Serial.println(slot);
  show_slot(slot);
}

// ---------- HELP ----------
static void print_help() {
  Serial.println("OK HELP");
  Serial.println("HELP");
  Serial.println("LIST");
  Serial.println("SHOW <slot>");
  Serial.println("DEF WAVE  slot=<n> type=<SQUARE|GAUSS> ch=<0|1|01|both> mode=<V|I> ...");
  Serial.println("  SQUARE: amp=<...mV|V|...uA|mA> width=<...us|ms|s>");
  Serial.println("  GAUSS : dur=<...us|ms|s> dt=<...us|ms|s> sigma=<...us|ms|s> amp=<...> vo=<...>");
  Serial.println("DEF TRAIN slot=<n> base=<waveSlot> period=<...us|ms|s|...Hz> (dur=<time> | count=<n>)");
  Serial.println("ARM <slot>");
  Serial.println("RUN");
  Serial.println("STOP");
  Serial.println("SAVE");
  Serial.println("LOAD");
  Serial.println("ERASE slot=<n> | ERASE ALL   # requires Y/N confirmation");
  Serial.println("TRIG in=<0|1> edge=<RISE|FALL> action=<ARM|RUN> slot=<n>");
  Serial.println("TRIGOFF in=<0|1>");
  Serial.println("Y / N  # confirm prompts");
}

// ---------- Trigger ISRs ----------
static void trigger_handle(volatile TriggerMap* tm) {
  if (!tm->enabled) return;
  int s = tm->slot;
  if (s < 0 || s >= SLOT_COUNT) return;
  if (trainRunning || eventRunning) return;

  if (tm->action == 0) arm_slot(s, true);
  else {
    if (!arm_slot(s, true)) return;
    run_armed();
  }
}
void trig0_isr() { trigger_handle(&trig0); }
void trig1_isr() { trigger_handle(&trig1); }

// ---------- Boot banner ----------
static void print_boot_banner() {
  Serial.println("Booting StimJim ParametricPulser on Teensy 3.5");
  Serial.println("Initializing inputs...");

  Serial.print("ADC offsets (+-2.5V): ");
  Serial.print(Stimjim.adcOffset25[0]); Serial.print(", ");
  Serial.println(Stimjim.adcOffset25[1]);

  Serial.print("ADC offsets (+-10V): ");
  Serial.print(Stimjim.adcOffset10[0]); Serial.print(", ");
  Serial.println(Stimjim.adcOffset10[1]);

  Serial.print("current offsets: ");
  Serial.print(Stimjim.currentOffsets[0]); Serial.print(", ");
  Serial.println(Stimjim.currentOffsets[1]);

  Serial.print("voltage offsets: ");
  Serial.print(Stimjim.voltageOffsets[0]); Serial.print(", ");
  Serial.println(Stimjim.voltageOffsets[1]);

  Serial.println("type HELP for a list of commands");
  Serial.println("Ready to go!");
}

// ---------- setup/loop ----------
void setup() {
  Serial.begin(256000);
  delay(100);

  Stimjim.begin();

  pinMode(LED0, OUTPUT);
  pinMode(LED1, OUTPUT);
  digitalWriteFast(LED0, LOW);
  digitalWriteFast(LED1, LOW);

  pinMode(IN0, INPUT);
  pinMode(IN1, INPUT);
  attachInterrupt(IN0, trig0_isr, RISING);
  attachInterrupt(IN1, trig1_isr, RISING);

  Stimjim.getAdcOffsets();
  Stimjim.getCurrentOffsets();
  Stimjim.getVoltageOffsets();

  eeprom_load(true);
  armedSlot = -1;
  gaussArmed = false;
  stop_all();

  print_boot_banner();
}

static void led_service() {
  uint32_t now = millis();
  if ((now - ledLastToggleMs) < LED_BLINK_MS) return;
  ledLastToggleMs = now;
  ledPhase = !ledPhase;
  digitalWriteFast(LED0, led0_active ? (ledPhase ? HIGH : LOW) : LOW);
  digitalWriteFast(LED1, led1_active ? (ledPhase ? HIGH : LOW) : LOW);
}

void loop() {
  led_service();

  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      lineBuf[lineLen] = 0;
      lineLen = 0;

      char lineWork[512];
      strncpy(lineWork, lineBuf, sizeof(lineWork)-1);
      lineWork[sizeof(lineWork)-1] = 0;
      char* p = lineWork;
      while (*p==' ' || *p=='\t') p++;
      if (*p == 0) continue;

      if ((streq(p,"Y") || streq(p,"y")) && pendingKind != PEND_NONE) { apply_pending_yes(); continue; }
      if ((streq(p,"N") || streq(p,"n")) && pendingKind != PEND_NONE) { apply_pending_no(); continue; }

      char cmdCopy[512];
      strncpy(cmdCopy, p, sizeof(cmdCopy)-1);
      cmdCopy[sizeof(cmdCopy)-1]=0;
      char* toks[64];
      int nt = tokenize(cmdCopy, toks, 64);
      if (nt <= 0) continue;

      if (pendingKind != PEND_NONE) {
        Serial.println("ERR code=PENDING msg=\"respond Y or N to confirmation\"");
        continue;
      }

      if (streq(toks[0],"HELP")) { print_help(); continue; }
      if (streq(toks[0],"LIST")) { list_filled(); continue; }
      if (streq(toks[0],"SHOW") && nt>=2) { show_slot(atoi(toks[1])); continue; }
      if (streq(toks[0],"ARM") && nt>=2) { arm_slot(atoi(toks[1])); continue; }
      if (streq(toks[0],"RUN")) { run_armed(); continue; }
      if (streq(toks[0],"STOP")) { stop_all(); Serial.println("OK STOP"); continue; }
      if (streq(toks[0],"SAVE")) { eeprom_save(); continue; }
      if (streq(toks[0],"LOAD")) { eeprom_load(false); armedSlot=-1; gaussArmed=false; Serial.println("OK DISARM"); continue; }

      if (streq(toks[0],"ERASE")) {
        if (nt>=2 && streq(toks[1],"ALL")) { pendingKind = PEND_ERASE_ALL; prompt_confirm("ERASE ALL"); continue; }
        int slot=-1;
        for (int i=1;i<nt;i++){
          const char* k; const char* v;
          if (!split_kv(toks[i], &k, &v)) continue;
          if (strncmp(k,"slot=",5)==0) slot = atoi(v);
        }
        if (slot < 0) { Serial.println("ERR ERASE code=BAD_ARG msg=\"use ERASE slot=<n> or ERASE ALL\""); continue; }
        pendingKind = PEND_ERASE_SLOT; pendingSlotIndex = slot;
        prompt_confirm("ERASE SLOT");
        continue;
      }

      if (streq(toks[0],"TRIG")) {
        int in=-1; int edge=RISING; uint8_t action=1; int slot=-1;
        for (int i=1;i<nt;i++){
          const char* k; const char* v;
          if (!split_kv(toks[i], &k, &v)) continue;
          if (strncmp(k,"in=",3)==0) in = atoi(v);
          else if (strncmp(k,"edge=",5)==0) parse_edge(v, &edge);
          else if (strncmp(k,"action=",7)==0) parse_action(v, &action);
          else if (strncmp(k,"slot=",5)==0) slot = atoi(v);
        }
        if (in<0 || in>1) { Serial.println("ERR TRIG code=BAD_ARG msg=\"in must be 0 or 1\""); continue; }
        if (slot<0 || slot>=SLOT_COUNT) { Serial.println("ERR TRIG code=RANGE msg=\"slot out of range\""); continue; }
        if (slots[slot].type == ST_EMPTY) { Serial.println("ERR TRIG code=EMPTY msg=\"slot empty\""); continue; }

        if (in==0) { trig0.enabled=true; trig0.edge=edge; trig0.action=action; trig0.slot=slot; attachInterrupt(IN0, trig0_isr, edge); }
        else { trig1.enabled=true; trig1.edge=edge; trig1.action=action; trig1.slot=slot; attachInterrupt(IN1, trig1_isr, edge); }

        Serial.print("OK TRIG in="); Serial.print(in);
        Serial.print(" edge="); Serial.print(edge==RISING?"RISE":"FALL");
        Serial.print(" action="); Serial.print(action==0?"ARM":"RUN");
        Serial.print(" slot="); Serial.println(slot);
        continue;
      }

      if (streq(toks[0],"TRIGOFF")) {
        int in=-1;
        for (int i=1;i<nt;i++){
          const char* k; const char* v;
          if (!split_kv(toks[i], &k, &v)) continue;
          if (strncmp(k,"in=",3)==0) in = atoi(v);
        }
        if (in<0 || in>1) { Serial.println("ERR TRIGOFF code=BAD_ARG msg=\"in must be 0 or 1\""); continue; }
        if (in==0) { trig0.enabled=false; trig0.slot=-1; attachInterrupt(IN0, trig0_isr, RISING); }
        else { trig1.enabled=false; trig1.slot=-1; attachInterrupt(IN1, trig1_isr, RISING); }
        Serial.print("OK TRIGOFF in="); Serial.println(in);
        continue;
      }

      if (streq(toks[0],"DEF")) {
        if (nt < 2) { Serial.println("ERR DEF code=BAD_ARG msg=\"use DEF WAVE ... or DEF TRAIN ...\""); continue; }

        if (streq(toks[1],"WAVE")) {
          int slot=-1; const char* type=nullptr; uint8_t chMask=0; uint8_t mode=0;
          const char* ampStr=nullptr; const char* widthStr=nullptr;
          const char* durStr=nullptr; const char* dtStr=nullptr; const char* sigmaStr=nullptr; const char* voStr=nullptr;

          for (int i=2;i<nt;i++){
            const char* k; const char* v;
            if (!split_kv(toks[i], &k, &v)) continue;
            if (strncmp(k,"slot=",5)==0) slot=atoi(v);
            else if (strncmp(k,"type=",5)==0) type=v;
            else if (strncmp(k,"ch=",3)==0) chMask=parse_chmask(v);
            else if (strncmp(k,"mode=",5)==0) parse_mode_vi(v,&mode);
            else if (strncmp(k,"amp=",4)==0) ampStr=v;
            else if (strncmp(k,"width=",6)==0) widthStr=v;
            else if (strncmp(k,"dur=",4)==0) durStr=v;
            else if (strncmp(k,"dt=",3)==0) dtStr=v;
            else if (strncmp(k,"sigma=",6)==0) sigmaStr=v;
            else if (strncmp(k,"vo=",3)==0) voStr=v;
          }

          if (slot<0 || slot>=SLOT_COUNT) { Serial.println("ERR DEF code=RANGE msg=\"slot out of range\""); continue; }
          if (!type) { Serial.println("ERR DEF code=BAD_ARG msg=\"type required\""); continue; }
          if (chMask==0) { Serial.println("ERR DEF code=BAD_ARG msg=\"ch required\""); continue; }
          if (!ampStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"amp required\""); continue; }

          if (streq(type,"SQUARE")) {
            if (!widthStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"width required\""); continue; }
            uint32_t width_us=0;
            if (!parse_time_us(widthStr,&width_us) || width_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"width like 200us|1ms|0.5s\""); continue; }
            int32_t amp=0;
            if (mode==0) { if (!parse_voltage_mV(ampStr,&amp)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp for mode=V like 1000mV or 1V\""); continue; } }
            else { if (!parse_current_uA(ampStr,&amp)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp for mode=I like 200uA or 0.2mA\""); continue; } }
            def_wave_square(slot,chMask,mode,amp,width_us);
            continue;
          }

          if (streq(type,"GAUSS")) {
            if (!durStr || !dtStr || !sigmaStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"dur, dt, sigma required\""); continue; }
            uint32_t dur_us=0, dt_us=0, sigma_us=0;
            if (!parse_time_us(durStr,&dur_us) || dur_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"dur like 200ms\""); continue; }
            if (!parse_time_us(dtStr,&dt_us) || dt_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"dt like 5ms\""); continue; }
            if (!parse_time_us(sigmaStr,&sigma_us) || sigma_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"sigma like 40ms\""); continue; }
            int32_t amp=0, vo=0;
            if (mode==0) {
              if (!parse_voltage_mV(ampStr,&amp)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp for mode=V like 7V or 7000mV\""); continue; }
              if (voStr && !parse_voltage_mV(voStr,&vo)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"vo for mode=V like 0V or 500mV\""); continue; }
            } else {
              if (!parse_current_uA(ampStr,&amp)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp for mode=I like 200uA\""); continue; }
              if (voStr && !parse_current_uA(voStr,&vo)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"vo for mode=I like 0uA\""); continue; }
            }
            def_wave_gauss(slot,chMask,mode,dur_us,dt_us,amp,vo,sigma_us);
            continue;
          }

          Serial.println("ERR DEF code=BAD_ARG msg=\"unknown WAVE type\"");
          continue;
        }

        if (streq(toks[1],"TRAIN")) {
          int slot=-1; int base=-1; const char* periodStr=nullptr; const char* durStr=nullptr; uint32_t count=0;
          for (int i=2;i<nt;i++){
            const char* k; const char* v;
            if (!split_kv(toks[i], &k, &v)) continue;
            if (strncmp(k,"slot=",5)==0) slot=atoi(v);
            else if (strncmp(k,"base=",5)==0) base=atoi(v);
            else if (strncmp(k,"period=",7)==0) periodStr=v;
            else if (strncmp(k,"dur=",4)==0) durStr=v;
            else if (strncmp(k,"count=",6)==0) parse_uint32_dec(v,&count);
            else if (strncmp(k,"freq=",5)==0) periodStr=v;
          }
          if (slot<0 || slot>=SLOT_COUNT) { Serial.println("ERR DEF code=RANGE msg=\"slot out of range\""); continue; }
          if (base<0 || base>=SLOT_COUNT) { Serial.println("ERR DEF code=BAD_ARG msg=\"base required\""); continue; }
          if (!periodStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"period or freq required\""); continue; }

          uint32_t period_us=0;
          if (!parse_time_us(periodStr,&period_us)) {
            double hz=0.0;
            if (parse_freq_hz(periodStr,&hz)) period_us = (uint32_t)llround(1000000.0 / hz);
            else { Serial.println("ERR DEF code=BAD_UNIT msg=\"period like 16.666ms or freq like 60Hz\""); continue; }
          }
          uint32_t dur_us=0;
          if (durStr) { if (!parse_time_us(durStr,&dur_us) || dur_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"dur like 2s\""); continue; } }
          if (count==0 && dur_us==0) { Serial.println("ERR DEF code=BAD_ARG msg=\"provide dur or count\""); continue; }
          def_train(slot,(uint8_t)base,period_us,dur_us,count);
          continue;
        }

        Serial.println("ERR DEF code=BAD_ARG msg=\"use DEF WAVE ... or DEF TRAIN ...\"");
        continue;
      }

      Serial.println("ERR code=UNKNOWN msg=\"unknown command (type HELP)\"");
      continue;

    } else {
      if (lineLen < (int)sizeof(lineBuf)-1) lineBuf[lineLen++] = c;
    }
  }
}
