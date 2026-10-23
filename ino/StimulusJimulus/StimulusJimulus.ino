/*
  StimulusJimulus (Teensy 3.5) — vNext (biphasic square + immediate trains)
  ---------------------------------------------------------------------
  Changes:
   0.1 HELP is verbose with explanations + examples.
   0.2 RUN prints full signal info (same as SHOW <slot> output) + "OK RUN".
   1) LEDs: solid ON while any program is running (WAVE or TRAIN), with minimum visible time.
   2) DOUT: single 3.3V event marker pulse at stimulus onset, user-controlled width, default enabled.
      Uses GPIO10 header, empirically mapped to Teensy digital pin 15.
   3) TRAIN: first base waveform starts immediately at train onset (t=0), then repeats every period.

  Core features:
   - DEF slot=<n> type=SQUARE|GAUSS|BIPHASIC_SQUARE|TRAIN
   - ARM / RUN / STOP
   - LIST (filled slots only) + SHOW
   - TRIG mapping (IN0/IN1) to ARM or RUN a slot
   - EEPROM persistence of slots + DOUT settings + per-slot overrides; disarmed after boot/load
   - Confirmation Y/N for ERASE and overwriting slots

  Notes:
   - One program runs at a time (global busy gate).
   - GAUSS samples are generated into a shared buffer at ARM time.
*/

#include <Stimjim.h>
#include <EEPROM.h>
#include <math.h>
#include <string.h>

// ---------------- Pins ----------------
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

// DOUT: GPIO10 -> Teensy digital pin 15 (your empirical mapping)
static const int DOUT_PIN = 15;

// ---------------- Constants ----------------
static const int SLOT_COUNT = 100;
static const uint16_t GAUSS_NMAX = 4096;

// ---------------- Slot model ----------------
enum StimType : uint8_t {
  ST_EMPTY=0,
  ST_WAVE_SQUARE=1,
  ST_WAVE_GAUSS=2,
  ST_WAVE_BIPHASIC_SQUARE=3,
  ST_TRAIN=4
};

struct WaveSquare {
  uint8_t chMask;     // bit0 ch0, bit1 ch1
  uint8_t mode;       // 0=V, 1=I
  int32_t amp;        // mV if V, uA if I
  uint32_t width_us;
};

struct WaveBiphasicSquare {
  uint8_t chMask;     // bit0 ch0, bit1 ch1
  uint8_t mode;       // 0=V, 1=I
  int32_t amp1;       // phase 1 amplitude: mV if V, uA if I
  uint32_t dur1_us;   // phase 1 duration
  uint32_t gap_us;    // interphase gap duration; may be 0
  int32_t amp2;       // phase 2 amplitude: mV if V, uA if I
  uint32_t dur2_us;   // phase 2 duration
};

struct WaveGauss {
  uint8_t chMask;
  uint8_t mode;       // 0=V, 1=I
  uint32_t dur_us;
  uint32_t dt_us;
  int32_t amp;        // mV or uA
  int32_t vo;         // mV or uA
  uint32_t sigma_us;
  uint16_t N;
  uint32_t crc32;
};

struct TrainSpec {
  uint8_t baseSlot;
  uint32_t period_us;
  uint32_t dur_us;    // used if count==0
  uint32_t count;     // used if >0
};

struct Slot {
  StimType type;
  union {
    WaveSquare         sq;
    WaveBiphasicSquare bi;
    WaveGauss          gs;
    TrainSpec          tr;
  } u;
};

static Slot slots[SLOT_COUNT];

// ---------------- DOUT config + overrides ----------------
// Global
static bool     dout_enabled = true;
static uint32_t dout_width_us = 200000; // 200ms default; no enforced minimum
// Per-slot overrides: 0=inherit, 1=force off, 2=force on; width 0=inherit
static uint8_t  slot_dout_mode[SLOT_COUNT];
static uint32_t slot_dout_width_us[SLOT_COUNT];

// DOUT runtime
static IntervalTimer doutOffTimer;
static volatile bool dout_high = false;

// ---------------- LED solid + minimum visible hold ----------------
static bool led0_active = false;
static bool led1_active = false;
static const uint32_t LED_MIN_ON_MS = 100;
static uint32_t ledHoldUntilMs = 0;
static uint8_t  ledHoldMask = 0;

static inline void led_begin(uint8_t chMask) {
  uint32_t now = millis();
  ledHoldMask |= (chMask & 0x3);
  uint32_t until = now + LED_MIN_ON_MS;
  if ((int32_t)(until - ledHoldUntilMs) > 0) ledHoldUntilMs = until;

  if (chMask & 0x1) { led0_active = true; digitalWriteFast(LED0, HIGH); }
  if (chMask & 0x2) { led1_active = true; digitalWriteFast(LED1, HIGH); }
}
static inline void led_end(uint8_t chMask) {
  if (chMask & 0x1) led0_active = false;
  if (chMask & 0x2) led1_active = false;
}
static void led_service() {
  uint32_t now = millis();
  bool hold = ((int32_t)(ledHoldUntilMs - now) > 0);

  bool on0 = led0_active || (hold && (ledHoldMask & 0x1));
  bool on1 = led1_active || (hold && (ledHoldMask & 0x2));

  digitalWriteFast(LED0, on0 ? HIGH : LOW);
  digitalWriteFast(LED1, on1 ? HIGH : LOW);

  if (!hold && !led0_active && !led1_active) ledHoldMask = 0;
}

// ---------------- Waveform runtime ----------------
static int armedSlot = -1;

static int16_t gauss_dac0[GAUSS_NMAX];
static int16_t gauss_dac1[GAUSS_NMAX];
static volatile bool gaussArmed = false;
static volatile uint16_t gaussN = 0;
static volatile uint32_t gaussDtUs = 0;
static volatile uint8_t gaussChMask = 0;
static volatile uint8_t gaussMode = 0;
static volatile uint16_t gaussIdx = 0;
static IntervalTimer gaussTimer;

static IntervalTimer squareEndTimer;

static IntervalTimer biphasicTimer;
static volatile uint8_t biphasicState = 0; // 0 idle, 1 phase1 active, 2 gap active, 3 phase2 active
static volatile uint8_t biphasicChMask = 0;
static volatile uint8_t biphasicMode = 0;
static volatile int32_t biphasicAmp2 = 0;
static volatile uint32_t biphasicGapUs = 0;
static volatile uint32_t biphasicDur2Us = 0;

static IntervalTimer trainTimer;
static volatile bool trainRunning = false;
static volatile bool eventRunning = false;
static volatile uint8_t eventChMask = 0; // channels involved in current program (for LEDs)
static volatile uint8_t trainBaseSlot = 0;
static volatile uint32_t trainStopUs = 0;
static volatile uint32_t trainRemaining = 0;
static volatile bool trainCountMode = false;

// ---------------- Trigger mapping ----------------
struct TriggerMap {
  bool enabled;
  int edge;       // RISING/FALLING
  uint8_t action; // 0=ARM, 1=RUN
  int slot;
};
static volatile TriggerMap trig0 = {false, RISING, 1, -1};
static volatile TriggerMap trig1 = {false, RISING, 1, -1};

// ---------------- Confirmation state ----------------
enum PendingKind : uint8_t { PEND_NONE=0, PEND_ERASE_SLOT=1, PEND_ERASE_ALL=2, PEND_OVERWRITE=3 };
static volatile PendingKind pendingKind = PEND_NONE;
static int pendingSlotIndex = -1;
static Slot pendingSlotValue;
static uint8_t pendingDoutMode = 0;
static uint32_t pendingDoutWidthUs = 0;

// ---------------- Serial line buffer ----------------
static char lineBuf[512];
static int  lineLen = 0;

// ---------------- CRC32 ----------------
static uint32_t crc32_update(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  while (len--) {
    crc ^= *data++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320UL & (-(int)(crc & 1)));
  }
  return ~crc;
}

// ---------------- EEPROM persistence ----------------
static const uint32_t EEPROM_MAGIC = 0x5050534A; // 'JSPP'
static const uint16_t EEPROM_VERSION = 4;        // v4: BIPHASIC_SQUARE + trimmed DEF syntax
static const int EEPROM_BASE = 0;

struct EepromHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t slotCount;
  uint32_t tableCrc;
  uint32_t bytes;
  uint8_t  valid;     // 0xA5
  uint8_t  reserved[7];
};

// ---------------- Helpers: parsing ----------------
static bool streq(const char* a, const char* b) { return strcmp(a,b)==0; }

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
// time parser: expects us|ms|s suffix, supports decimals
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
  if (us < 0.0 || us > 4294967295.0) return false;
  *out_us = (uint32_t)llround(us);
  return true;
}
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
  if (endp == num || v <= 0.0) return false;
  *out_hz = v;
  return true;
}
// amplitude parsers: V/mV -> mV, uA/mA -> uA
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
  *out_mV=(int32_t)llround(v*mult);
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
  *out_uA=(int32_t)llround(v*mult);
  return true;
}

// ---------------- Printing helpers ----------------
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

// ---------------- DOUT helpers ----------------
static inline bool dout_effective_enabled(int slot) {
  uint8_t m = slot_dout_mode[slot];
  if (m == 1) return false;
  if (m == 2) return true;
  return dout_enabled;
}
static inline uint32_t dout_effective_width_us(int slot) {
  return slot_dout_width_us[slot] ? slot_dout_width_us[slot] : dout_width_us;
}
static void dout_off_isr() {
  doutOffTimer.end();
  digitalWriteFast(DOUT_PIN, LOW);
  dout_high = false;
}
static inline void dout_pulse(uint32_t width_us) {
  // Caller is responsible for checking the effective global/per-slot enable state.
  // This allows per-slot dout=1 to override global DOUT enabled=0.
  // width_us must be >0; there is no firmware-enforced minimum pulse width.
  if (width_us == 0) return;
  digitalWriteFast(DOUT_PIN, HIGH);
  dout_high = true;
  doutOffTimer.begin(dout_off_isr, width_us);
}

// ---------------- Safety: outputs ----------------
static inline void groundAllOutputs() {
  Stimjim.setOutputMode(0, 3);
  Stimjim.setOutputMode(1, 3);
  Stimjim.writeToDacs((int16_t)Stimjim.voltageOffsets[0], (int16_t)Stimjim.voltageOffsets[1]);
}
static void stop_all(bool hard_led=false) {
  gaussTimer.end();
  squareEndTimer.end();
  biphasicTimer.end();
  biphasicState = 0;
  trainTimer.end();
  doutOffTimer.end();
  eventRunning = false;
  trainRunning = false;

  if (hard_led) {
    led0_active=false; led1_active=false;
    ledHoldMask=0; ledHoldUntilMs=0;
    digitalWriteFast(LED0, LOW);
    digitalWriteFast(LED1, LOW);
  } else {
    led_end(0x3);
  }

  digitalWriteFast(DOUT_PIN, LOW);
  dout_high = false;

  groundAllOutputs();
}

// ---------------- CRC for GAUSS params ----------------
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

// ---------------- EEPROM CRC (slots + DOUT settings + overrides) ----------------
static uint32_t compute_table_crc() {
  uint32_t crc=0;
  crc = crc32_update(crc, (const uint8_t*)&EEPROM_VERSION, sizeof(EEPROM_VERSION));
  for (int i=0;i<SLOT_COUNT;i++){
    crc = crc32_update(crc, (const uint8_t*)&slots[i].type, sizeof(slots[i].type));
    crc = crc32_update(crc, (const uint8_t*)&slots[i].u, sizeof(slots[i].u));
  }
  uint8_t de = (uint8_t)(dout_enabled ? 1 : 0);
  crc = crc32_update(crc, (const uint8_t*)&de, sizeof(de));
  crc = crc32_update(crc, (const uint8_t*)&dout_width_us, sizeof(dout_width_us));
  crc = crc32_update(crc, (const uint8_t*)slot_dout_mode, sizeof(slot_dout_mode));
  crc = crc32_update(crc, (const uint8_t*)slot_dout_width_us, sizeof(slot_dout_width_us));
  return crc;
}

static void slots_clear_all() {
  for (int i=0;i<SLOT_COUNT;i++) slots[i].type = ST_EMPTY;
}
static void dout_defaults() {
  dout_enabled = true;
  dout_width_us = 200000;
  for (int i=0;i<SLOT_COUNT;i++){ slot_dout_mode[i]=0; slot_dout_width_us[i]=0; }
}

static void eeprom_save() {
  EepromHeader hdr;
  hdr.magic = EEPROM_MAGIC;
  hdr.version = EEPROM_VERSION;
  hdr.slotCount = SLOT_COUNT;
  hdr.valid = 0;

  hdr.bytes = (uint32_t)(sizeof(Slot)*SLOT_COUNT
              + sizeof(uint8_t) + sizeof(uint32_t)
              + sizeof(slot_dout_mode) + sizeof(slot_dout_width_us));

  hdr.tableCrc = compute_table_crc();
  memset(hdr.reserved, 0, sizeof(hdr.reserved));

  EEPROM.put(EEPROM_BASE, hdr);

  int off = EEPROM_BASE + (int)sizeof(EepromHeader);
  for (int i=0;i<SLOT_COUNT;i++) EEPROM.put(off + i*(int)sizeof(Slot), slots[i]);
  off += (int)sizeof(Slot)*SLOT_COUNT;

  uint8_t de = (uint8_t)(dout_enabled ? 1 : 0);
  EEPROM.put(off, de); off += (int)sizeof(de);
  EEPROM.put(off, dout_width_us); off += (int)sizeof(dout_width_us);

  for (int i=0;i<SLOT_COUNT;i++) EEPROM.put(off + i*(int)sizeof(slot_dout_mode[0]), slot_dout_mode[i]);
  off += (int)sizeof(slot_dout_mode);

  for (int i=0;i<SLOT_COUNT;i++) EEPROM.put(off + i*(int)sizeof(slot_dout_width_us[0]), slot_dout_width_us[i]);
  off += (int)sizeof(slot_dout_width_us);

  hdr.valid = 0xA5;
  EEPROM.put(EEPROM_BASE, hdr);

  Serial.print("OK SAVE crc=");
  Serial.println(hdr.tableCrc, HEX);
}

static void eeprom_load(bool quiet=false) {
  EepromHeader hdr;
  EEPROM.get(EEPROM_BASE, hdr);

  bool ok = (hdr.magic==EEPROM_MAGIC && hdr.version==EEPROM_VERSION && hdr.slotCount==SLOT_COUNT && hdr.valid==0xA5);
  if (!ok) {
    slots_clear_all();
    dout_defaults();
    if (!quiet) Serial.println("WARN LOAD msg=\"no valid EEPROM table; defaults loaded\"");
    return;
  }

  int off = EEPROM_BASE + (int)sizeof(EepromHeader);
  for (int i=0;i<SLOT_COUNT;i++) EEPROM.get(off + i*(int)sizeof(Slot), slots[i]);
  off += (int)sizeof(Slot)*SLOT_COUNT;

  uint8_t de=1;
  EEPROM.get(off, de); off += (int)sizeof(de);
  dout_enabled = (de != 0);
  EEPROM.get(off, dout_width_us); off += (int)sizeof(dout_width_us);

  for (int i=0;i<SLOT_COUNT;i++) EEPROM.get(off + i*(int)sizeof(slot_dout_mode[0]), slot_dout_mode[i]);
  off += (int)sizeof(slot_dout_mode);

  for (int i=0;i<SLOT_COUNT;i++) EEPROM.get(off + i*(int)sizeof(slot_dout_width_us[0]), slot_dout_width_us[i]);
  off += (int)sizeof(slot_dout_width_us);

  uint32_t crc = compute_table_crc();
  if (crc != hdr.tableCrc) {
    slots_clear_all();
    dout_defaults();
    if (!quiet) Serial.println("WARN LOAD msg=\"CRC mismatch; defaults loaded\"");
    return;
  }

  if (!quiet) {
    Serial.print("OK LOAD crc=");
    Serial.println(crc, HEX);
  }
}

// ---------------- SHOW/LIST ----------------
static void emit_slot_line(int idx, const char* prefix) {
  // prefix examples:
  //   "OK SHOW" , "OK DEF", "OK ARM", "OK RUN", or "slot"
  if (idx < 0 || idx >= SLOT_COUNT) {
    Serial.print("ERR ");
    Serial.print(prefix);
    Serial.println(" code=RANGE msg=\"slot out of range\"");
    return;
  }
  Slot& s = slots[idx];
  if (s.type == ST_EMPTY) {
    Serial.print(prefix);
    Serial.print(" slot=");
    Serial.print(idx);
    Serial.println(" empty=1");
    return;
  }

  // Start of line
  Serial.print(prefix);
  Serial.print(" slot=");
  Serial.print(idx);
  Serial.print(" ");

  if (s.type == ST_WAVE_SQUARE) {
    Serial.print("type=SQUARE ch="); Serial.print(chmask_str(s.u.sq.chMask));
    Serial.print(" mode="); Serial.print(mode_str(s.u.sq.mode));
    Serial.print(" amp=");
    if (s.u.sq.mode==0) { Serial.print(s.u.sq.amp); Serial.print("mV"); }
    else { Serial.print(s.u.sq.amp); Serial.print("uA"); }
    Serial.print(" width="); print_time_compact(s.u.sq.width_us);
  } else if (s.type == ST_WAVE_BIPHASIC_SQUARE) {
    Serial.print("type=BIPHASIC_SQUARE ch="); Serial.print(chmask_str(s.u.bi.chMask));
    Serial.print(" mode="); Serial.print(mode_str(s.u.bi.mode));
    Serial.print(" amp1=");
    if (s.u.bi.mode==0) { Serial.print(s.u.bi.amp1); Serial.print("mV"); }
    else { Serial.print(s.u.bi.amp1); Serial.print("uA"); }
    Serial.print(" dur1="); print_time_compact(s.u.bi.dur1_us);
    Serial.print(" gap="); print_time_compact(s.u.bi.gap_us);
    Serial.print(" amp2=");
    if (s.u.bi.mode==0) { Serial.print(s.u.bi.amp2); Serial.print("mV"); }
    else { Serial.print(s.u.bi.amp2); Serial.print("uA"); }
    Serial.print(" dur2="); print_time_compact(s.u.bi.dur2_us);
  } else if (s.type == ST_WAVE_GAUSS) {
    Serial.print("type=GAUSS ch="); Serial.print(chmask_str(s.u.gs.chMask));
    Serial.print(" mode="); Serial.print(mode_str(s.u.gs.mode));
    Serial.print(" dur="); print_time_compact(s.u.gs.dur_us);
    Serial.print(" dt=");  print_time_compact(s.u.gs.dt_us);
    Serial.print(" amp=");
    if (s.u.gs.mode==0) { Serial.print(s.u.gs.amp); Serial.print("mV"); Serial.print(" vo="); Serial.print(s.u.gs.vo); Serial.print("mV"); }
    else { Serial.print(s.u.gs.amp); Serial.print("uA"); Serial.print(" vo="); Serial.print(s.u.gs.vo); Serial.print("uA"); }
    Serial.print(" sigma="); print_time_compact(s.u.gs.sigma_us);
    Serial.print(" N="); Serial.print(s.u.gs.N);
    Serial.print(" crc="); Serial.print(s.u.gs.crc32, HEX);
  } else if (s.type == ST_TRAIN) {
    Serial.print("type=TRAIN base="); Serial.print(s.u.tr.baseSlot);
    Serial.print(" period="); print_time_compact(s.u.tr.period_us);
    if (s.u.tr.count > 0) { Serial.print(" count="); Serial.print(s.u.tr.count); }
    else { Serial.print(" dur="); print_time_compact(s.u.tr.dur_us); }
  }

  // DOUT effective settings for this slot
  Serial.print(" dout=");
  Serial.print(dout_effective_enabled(idx) ? "on" : "off");
  Serial.print(" dout_width=");
  print_time_compact(dout_effective_width_us(idx));
  Serial.println();
}

static void show_slot(int idx) {
  emit_slot_line(idx, "OK SHOW");
}

static void list_filled() {
  Serial.println("OK LIST");
  for (int i=0;i<SLOT_COUNT;i++) {
    if (slots[i].type != ST_EMPTY) emit_slot_line(i, "slot");
  }
}

// ---------------- GAUSS compute + ISR ----------------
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

static void gauss_isr() {
  if (!eventRunning) return;
  uint16_t i = gaussIdx;
  if (i >= gaussN) {
    gaussTimer.end();
    eventRunning = false;
    // In a train, LED remains ON for entire train; otherwise end it here
    if (!trainRunning) led_end(eventChMask);
    groundAllOutputs();
    return;
  }
  if (gaussChMask & 0x1) Stimjim.writeToDac(0, gauss_dac0[i]);
  if (gaussChMask & 0x2) Stimjim.writeToDac(1, gauss_dac1[i]);
  gaussIdx = i + 1;
}

// ---------------- SQUARE end ISR ----------------
static void square_end_isr() {
  squareEndTimer.end();
  eventRunning = false;
  if (!trainRunning) led_end(eventChMask);
  groundAllOutputs();
}

// ---------------- Arm / Run ----------------
static bool arm_slot(int idx, bool quiet=false) {
  if (idx < 0 || idx >= SLOT_COUNT) { if(!quiet) Serial.println("ERR ARM code=RANGE msg=\"slot out of range\""); return false; }
  if (slots[idx].type == ST_EMPTY) { if(!quiet) Serial.println("ERR ARM code=EMPTY msg=\"slot empty\""); return false; }
  if (trainRunning || eventRunning) { if(!quiet) Serial.println("ERR ARM code=BUSY msg=\"device busy; STOP first\""); return false; }

  if (slots[idx].type == ST_TRAIN) {
    uint8_t b = slots[idx].u.tr.baseSlot;
    if (b >= SLOT_COUNT) { if(!quiet) Serial.println("ERR ARM code=BAD_ARG msg=\"base out of range\""); return false; }
    if (slots[b].type != ST_WAVE_SQUARE && slots[b].type != ST_WAVE_GAUSS && slots[b].type != ST_WAVE_BIPHASIC_SQUARE) { if(!quiet) Serial.println("ERR ARM code=BAD_ARG msg=\"base must be a waveform slot\""); return false; }
    if (slots[b].type == ST_WAVE_GAUSS) {
      if (!compute_gauss_table(&slots[b].u.gs)) { if(!quiet) Serial.println("ERR ARM code=COMPUTE msg=\"gauss compute failed\""); return false; }
    } else gaussArmed = false;
  } else if (slots[idx].type == ST_WAVE_GAUSS) {
    if (!compute_gauss_table(&slots[idx].u.gs)) { if(!quiet) Serial.println("ERR ARM code=COMPUTE msg=\"gauss compute failed\""); return false; }
  } else gaussArmed = false;

  armedSlot = idx;
  if (!quiet) { emit_slot_line(idx, "OK ARM"); }
  return true;
}

static inline void set_output_mode_mask(uint8_t chMask, uint8_t mode) {
  if (chMask & 0x1) Stimjim.setOutputMode(0, mode);
  if (chMask & 0x2) Stimjim.setOutputMode(1, mode);
}

static inline int16_t amp_to_dac(uint8_t ch, uint8_t mode, int32_t amp) {
  if (mode == 0) return (int16_t)((double)amp / MILLIVOLTS_PER_DAC + Stimjim.voltageOffsets[ch]);
  return (int16_t)((double)amp / MICROAMPS_PER_DAC + Stimjim.currentOffsets[ch]);
}

static inline void write_amp_to_outputs(uint8_t chMask, uint8_t mode, int32_t amp) {
  int16_t d0 = amp_to_dac(0, mode, amp);
  int16_t d1 = amp_to_dac(1, mode, amp);
  if ((chMask & 0x1) && (chMask & 0x2)) Stimjim.writeToDacs(d0, d1);
  else if (chMask & 0x1) Stimjim.writeToDac(0, d0);
  else if (chMask & 0x2) Stimjim.writeToDac(1, d1);
}

static void begin_square_event(const WaveSquare* sq) {
  // DOUT at program onset only (not per-pulse in trains)
  if (!trainRunning && dout_effective_enabled(armedSlot)) dout_pulse(dout_effective_width_us(armedSlot));

  led_begin(sq->chMask);
  set_output_mode_mask(sq->chMask, sq->mode);
  write_amp_to_outputs(sq->chMask, sq->mode, sq->amp);

  eventRunning = true;
  eventChMask = sq->chMask;
  squareEndTimer.begin(square_end_isr, sq->width_us);
}

static void biphasic_timer_isr();

static void biphasic_start_phase2() {
  set_output_mode_mask(biphasicChMask, biphasicMode);
  write_amp_to_outputs(biphasicChMask, biphasicMode, biphasicAmp2);
  biphasicState = 3;
  biphasicTimer.begin(biphasic_timer_isr, biphasicDur2Us);
}

static void biphasic_timer_isr() {
  biphasicTimer.end();
  if (!eventRunning) return;

  if (biphasicState == 1) {
    // End phase 1 and enter interphase gap.
    groundAllOutputs();
    if (biphasicGapUs > 0) {
      biphasicState = 2;
      biphasicTimer.begin(biphasic_timer_isr, biphasicGapUs);
      return;
    }
    biphasic_start_phase2();
    return;
  }

  if (biphasicState == 2) {
    biphasic_start_phase2();
    return;
  }

  // End phase 2.
  biphasicState = 0;
  eventRunning = false;
  if (!trainRunning) led_end(eventChMask);
  groundAllOutputs();
}

static void begin_biphasic_square_event(const WaveBiphasicSquare* bi) {
  // DOUT at program onset only (not per-pulse in trains)
  if (!trainRunning && dout_effective_enabled(armedSlot)) dout_pulse(dout_effective_width_us(armedSlot));

  biphasicChMask = bi->chMask;
  biphasicMode = bi->mode;
  biphasicAmp2 = bi->amp2;
  biphasicGapUs = bi->gap_us;
  biphasicDur2Us = bi->dur2_us;
  biphasicState = 1;

  led_begin(bi->chMask);
  set_output_mode_mask(bi->chMask, bi->mode);
  write_amp_to_outputs(bi->chMask, bi->mode, bi->amp1);

  eventRunning = true;
  eventChMask = bi->chMask;
  biphasicTimer.begin(biphasic_timer_isr, bi->dur1_us);
}

static void begin_gauss_event() {
  if (!trainRunning && dout_effective_enabled(armedSlot)) dout_pulse(dout_effective_width_us(armedSlot));

  led_begin(gaussChMask);

  if (gaussChMask & 0x1) Stimjim.setOutputMode(0, gaussMode);
  if (gaussChMask & 0x2) Stimjim.setOutputMode(1, gaussMode);

  gaussIdx = 0;
  eventRunning = true;
  eventChMask = gaussChMask;
  gaussTimer.begin(gauss_isr, gaussDtUs);
}

static bool start_wave_once(uint8_t waveSlot) {
  if (eventRunning) return false;
  if (waveSlot >= SLOT_COUNT) return false;
  Slot& s = slots[waveSlot];
  if (s.type == ST_WAVE_SQUARE) { begin_square_event(&s.u.sq); return true; }
  if (s.type == ST_WAVE_BIPHASIC_SQUARE) { begin_biphasic_square_event(&s.u.bi); return true; }
  if (s.type == ST_WAVE_GAUSS) { if (!gaussArmed) return false; begin_gauss_event(); return true; }
  return false;
}

static void train_tick_isr() {
  if (!trainRunning) return;

  if (trainCountMode) {
    if (trainRemaining == 0) {
      trainTimer.end();
      trainRunning = false;
      led_end(eventChMask);
      groundAllOutputs();
      return;
    }
  } else {
    uint32_t now = micros();
    if ((int32_t)(now - trainStopUs) >= 0) {
      trainTimer.end();
      trainRunning = false;
      led_end(eventChMask);
      groundAllOutputs();
      return;
    }
  }

  if (eventRunning) return;
  if (start_wave_once(trainBaseSlot)) {
    if (trainCountMode && trainRemaining > 0) {
      trainRemaining--;
      if (trainRemaining == 0) {
        // Last scheduled pulse has just been launched. Let the waveform ISR end the LED
        // and ground outputs when the pulse itself finishes; do not hold the train busy
        // for an extra period.
        trainTimer.end();
        trainRunning = false;
      }
    }
  }
}

static bool run_armed() {
  if (armedSlot < 0 || armedSlot >= SLOT_COUNT) { Serial.println("ERR RUN code=NOARM msg=\"no slot armed\""); return false; }
  if (trainRunning || eventRunning) { Serial.println("ERR RUN code=BUSY msg=\"device busy; STOP first\""); return false; }

  Slot& s = slots[armedSlot];
  groundAllOutputs();

  if (s.type == ST_WAVE_SQUARE || s.type == ST_WAVE_BIPHASIC_SQUARE) {
    start_wave_once((uint8_t)armedSlot);
    emit_slot_line(armedSlot, "OK RUN");
    return true;
  }
  if (s.type == ST_WAVE_GAUSS) {
    if (!gaussArmed) { Serial.println("ERR RUN code=NOTARMED msg=\"ARM GAUSS slot first\""); return false; }
    start_wave_once((uint8_t)armedSlot);
    emit_slot_line(armedSlot, "OK RUN");
    return true;
  }
  if (s.type == ST_TRAIN) {
    uint8_t base = s.u.tr.baseSlot;
    if (base >= SLOT_COUNT) { Serial.println("ERR RUN code=BAD_ARG msg=\"base out of range\""); return false; }
    if (slots[base].type == ST_WAVE_GAUSS && !gaussArmed) { Serial.println("ERR RUN code=NOTARMED msg=\"ARM train slot first\""); return false; }

    // DOUT at TRAIN start only
    if (dout_effective_enabled(armedSlot)) dout_pulse(dout_effective_width_us(armedSlot));

    // LEDs solid for full train (use base channel mask)
    uint8_t cm = 0;
    if (slots[base].type == ST_WAVE_SQUARE) cm = slots[base].u.sq.chMask;
    else if (slots[base].type == ST_WAVE_BIPHASIC_SQUARE) cm = slots[base].u.bi.chMask;
    else if (slots[base].type == ST_WAVE_GAUSS) cm = slots[base].u.gs.chMask;
    eventChMask = cm;
    led_begin(cm);

    trainBaseSlot = base;
    trainCountMode = (s.u.tr.count > 0);
    trainRemaining = s.u.tr.count;
    trainStopUs = micros() + s.u.tr.dur_us;
    trainRunning = true;

    // First pulse occurs at train onset (t=0). The train period is the spacing
    // between pulse onsets, not an initial delay before the first pulse.
    if (!start_wave_once(trainBaseSlot)) {
      trainRunning = false;
      led_end(cm);
      groundAllOutputs();
      Serial.println("ERR RUN code=START msg=\"could not start train base waveform\"");
      return false;
    }

    bool morePulsesExpected = true;
    if (trainCountMode) {
      if (trainRemaining > 0) trainRemaining--;
      morePulsesExpected = (trainRemaining > 0);
    } else {
      morePulsesExpected = (s.u.tr.dur_us > s.u.tr.period_us);
    }

    if (morePulsesExpected) {
      trainTimer.begin(train_tick_isr, s.u.tr.period_us);
    } else {
      // Do not keep TRAIN state alive after the final/only immediate pulse.
      // The waveform-end ISR will finish LED/output cleanup.
      trainRunning = false;
    }

    emit_slot_line(armedSlot, "OK RUN");
    return true;
  }

  Serial.println("ERR RUN code=TYPE msg=\"armed slot invalid\"");
  return false;
}

// ---------------- Confirmation apply/cancel ----------------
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
      slot_dout_mode[s] = 0;
      slot_dout_width_us[s] = 0;
      if (armedSlot == s) { armedSlot = -1; gaussArmed=false; }
      Serial.print("OK ERASE slot="); Serial.println(s);
    } else Serial.println("ERR ERASE code=RANGE msg=\"slot out of range\"");
  } else if (pendingKind == PEND_ERASE_ALL) {
    slots_clear_all();
    for (int i=0;i<SLOT_COUNT;i++){ slot_dout_mode[i]=0; slot_dout_width_us[i]=0; }
    armedSlot = -1; gaussArmed=false;
    Serial.println("OK ERASE all=1");
  } else if (pendingKind == PEND_OVERWRITE) {
    int s = pendingSlotIndex;
    if (s >= 0 && s < SLOT_COUNT) {
      slots[s] = pendingSlotValue;
      slot_dout_mode[s] = pendingDoutMode;
      slot_dout_width_us[s] = pendingDoutWidthUs;
      emit_slot_line(s, "OK DEF");
    } else Serial.println("ERR DEF code=RANGE msg=\"slot out of range\"");
  }
  pending_clear();
}
static void apply_pending_no() { Serial.println("OK CANCEL"); pending_clear(); }

static bool slot_needs_overwrite_confirm(int slot) {
  return (slot >=0 && slot < SLOT_COUNT && slots[slot].type != ST_EMPTY);
}

// ---------------- DEF helpers ----------------
static void def_store_overrides_or_pending(int slot, int dout_override, uint32_t dout_w_us, bool pending) {
  uint8_t mode = 0;
  uint32_t w = 0;
  if (dout_override >= 0) mode = (dout_override==0) ? 1 : 2; // 0->force off, 1->force on
  if (dout_w_us) { w = dout_w_us; }

  if (pending) { pendingDoutMode = mode; pendingDoutWidthUs = w; }
  else { slot_dout_mode[slot] = mode; slot_dout_width_us[slot] = w; }
}

static uint32_t waveform_total_us(uint8_t slot) {
  if (slot >= SLOT_COUNT) return 0;
  Slot& s = slots[slot];
  if (s.type == ST_WAVE_SQUARE) return s.u.sq.width_us;
  if (s.type == ST_WAVE_GAUSS) return s.u.gs.dur_us;
  if (s.type == ST_WAVE_BIPHASIC_SQUARE) {
    uint64_t total = (uint64_t)s.u.bi.dur1_us + (uint64_t)s.u.bi.gap_us + (uint64_t)s.u.bi.dur2_us;
    if (total > 0xFFFFFFFFULL) return 0xFFFFFFFFUL;
    return (uint32_t)total;
  }
  return 0;
}


static void def_wave_square(int slot, uint8_t chMask, uint8_t mode, int32_t amp, uint32_t width_us,
                            int dout_override, uint32_t dout_w_us) {
  Slot s; s.type = ST_WAVE_SQUARE;
  s.u.sq.chMask = chMask;
  s.u.sq.mode = mode;
  s.u.sq.amp = amp;
  s.u.sq.width_us = width_us;

  if (slot_needs_overwrite_confirm(slot)) {
    pendingKind = PEND_OVERWRITE;
    pendingSlotIndex = slot;
    pendingSlotValue = s;
    def_store_overrides_or_pending(slot, dout_override, dout_w_us, true);
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  def_store_overrides_or_pending(slot, dout_override, dout_w_us, false);
  emit_slot_line(slot, "OK DEF");
}

static void def_wave_biphasic_square(int slot, uint8_t chMask, uint8_t mode,
                                      int32_t amp1, uint32_t dur1_us,
                                      uint32_t gap_us, int32_t amp2, uint32_t dur2_us,
                                      int dout_override, uint32_t dout_w_us) {
  uint64_t total = (uint64_t)dur1_us + (uint64_t)gap_us + (uint64_t)dur2_us;
  if (dur1_us == 0 || dur2_us == 0) {
    Serial.println("ERR DEF code=BAD_ARG msg=\"dur1 and dur2 must be >0\"");
    return;
  }
  if (total > 0xFFFFFFFFULL) {
    Serial.println("ERR DEF code=LIMIT msg=\"total biphasic duration too long\"");
    return;
  }

  Slot s; s.type = ST_WAVE_BIPHASIC_SQUARE;
  s.u.bi.chMask = chMask;
  s.u.bi.mode = mode;
  s.u.bi.amp1 = amp1;
  s.u.bi.dur1_us = dur1_us;
  s.u.bi.gap_us = gap_us;
  s.u.bi.amp2 = amp2;
  s.u.bi.dur2_us = dur2_us;

  if (slot_needs_overwrite_confirm(slot)) {
    pendingKind = PEND_OVERWRITE;
    pendingSlotIndex = slot;
    pendingSlotValue = s;
    def_store_overrides_or_pending(slot, dout_override, dout_w_us, true);
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  def_store_overrides_or_pending(slot, dout_override, dout_w_us, false);
  emit_slot_line(slot, "OK DEF");
}

static void def_wave_gauss(int slot, uint8_t chMask, uint8_t mode,
                           uint32_t dur_us, uint32_t dt_us,
                           int32_t amp, int32_t vo, uint32_t sigma_us,
                           int dout_override, uint32_t dout_w_us) {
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
    pendingKind = PEND_OVERWRITE;
    pendingSlotIndex = slot;
    pendingSlotValue = s;
    def_store_overrides_or_pending(slot, dout_override, dout_w_us, true);
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  def_store_overrides_or_pending(slot, dout_override, dout_w_us, false);
  emit_slot_line(slot, "OK DEF");
}

static void def_train(int slot, uint8_t baseSlot, uint32_t period_us, uint32_t dur_us, uint32_t count,
                      int dout_override, uint32_t dout_w_us) {
  if (baseSlot >= SLOT_COUNT) { Serial.println("ERR DEF code=BAD_ARG msg=\"base out of range\""); return; }
  if (!(slots[baseSlot].type == ST_WAVE_SQUARE || slots[baseSlot].type == ST_WAVE_GAUSS || slots[baseSlot].type == ST_WAVE_BIPHASIC_SQUARE)) {
    Serial.println("ERR DEF code=BAD_ARG msg=\"base must reference a defined waveform slot\"");
    return;
  }
  if (period_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"period required\""); return; }
  if (count == 0 && dur_us == 0) { Serial.println("ERR DEF code=BAD_ARG msg=\"dur or count required\""); return; }

  uint32_t base_us = waveform_total_us(baseSlot);
  if (base_us > 0 && period_us < base_us) {
    Serial.print("ERR DEF code=BAD_ARG msg=\"period shorter than base waveform\" base_us=");
    Serial.println(base_us);
    return;
  }

  Slot s; s.type = ST_TRAIN;
  s.u.tr.baseSlot = baseSlot;
  s.u.tr.period_us = period_us;
  s.u.tr.dur_us = dur_us;
  s.u.tr.count = count;

  if (slot_needs_overwrite_confirm(slot)) {
    pendingKind = PEND_OVERWRITE;
    pendingSlotIndex = slot;
    pendingSlotValue = s;
    def_store_overrides_or_pending(slot, dout_override, dout_w_us, true);
    prompt_confirm("OVERWRITE SLOT");
    return;
  }
  slots[slot] = s;
  def_store_overrides_or_pending(slot, dout_override, dout_w_us, false);
  emit_slot_line(slot, "OK DEF");
}

// ---------------- HELP ----------------
static void print_help_verbose() {
  Serial.println("OK HELP");
  Serial.println("");
  Serial.println("StimulusJimulus CLI (Teensy 3.5)");
  Serial.println("----------------------------------------");
  Serial.println("General rules:");
  Serial.println("  * One command per line (press Enter).");
  Serial.println("  * Times REQUIRE units (no space): us | ms | s    e.g. 200us, 5ms, 2s");
  Serial.println("  * Voltage amplitudes: mV | V                  e.g. 7000mV or 7V");
  Serial.println("  * Current amplitudes: uA | mA                 e.g. 200uA or 0.2mA");
  Serial.println("");
  Serial.println("Core workflow:");
  Serial.println("  DEF ...   -> define waveforms/trains in slots (0..99)");
  Serial.println("  ARM <n>   -> prepare slot n (required for GAUSS)");
  Serial.println("  RUN       -> run the armed slot (echoes the full slot definition)");
  Serial.println("  STOP      -> immediate stop + outputs grounded + DOUT forced low");
  Serial.println("");
  Serial.println("Commands:");
  Serial.println("  HELP");
  Serial.println("    Show this help text.");
  Serial.println("");
  Serial.println("  LIST");
  Serial.println("    Show all FILLED slots with arguments (same format as SHOW).");
  Serial.println("");
  Serial.println("  SHOW <slot>");
  Serial.println("    Show one slot definition.");
  Serial.println("");
  Serial.println("  DEF slot=<n> type=SQUARE ch=<0|1|01|both> mode=<V|I> amp=<...> width=<...> [dout=<0|1>] [dout_width=<...>]");
  Serial.println("    Define a single monophasic square pulse.");
  Serial.println("    Examples:");
  Serial.println("      DEF slot=0 type=SQUARE ch=0 mode=V amp=2V width=200us");
  Serial.println("      DEF slot=2 type=SQUARE ch=1 mode=I amp=-200uA width=1ms dout=0");
  Serial.println("");
  Serial.println("  DEF slot=<n> type=BIPHASIC_SQUARE ch=<0|1|01|both> mode=<V|I> amp1=<...> dur1=<...> gap=<...> amp2=<...> dur2=<...> [dout=<0|1>] [dout_width=<...>]");
  Serial.println("    Define a two-phase square pulse: phase 1, interphase gap, phase 2.");
  Serial.println("    Example:");
  Serial.println("      DEF slot=5 type=BIPHASIC_SQUARE ch=0 mode=I amp1=100uA dur1=200us gap=50us amp2=-100uA dur2=200us");
  Serial.println("");
  Serial.println("  DEF slot=<n> type=GAUSS ch=<0|1|01|both> mode=<V|I> amp=<...> vo=<...> dur=<...> dt=<...> sigma=<...> [dout=<0|1>] [dout_width=<...>]");
  Serial.println("    Define a Gaussian waveform (mu is centered at dur/2).");
  Serial.println("    Example:");
  Serial.println("      DEF slot=1 type=GAUSS ch=0 mode=V amp=7V vo=0V dur=200ms dt=5ms sigma=40ms");
  Serial.println("");
  Serial.println("  DEF slot=<n> type=TRAIN base=<waveSlot> period=<...us|ms|s|...Hz> (dur=<...> | count=<n>) [dout=<0|1>] [dout_width=<...>]");
  Serial.println("    Define a train wrapper that repeats a base waveform slot.");
  Serial.println("    First pulse starts immediately at train onset; period controls spacing between pulse onsets.");
  Serial.println("    Examples:");
  Serial.println("      DEF slot=6 type=TRAIN base=5 period=10ms count=20");
  Serial.println("      DEF slot=7 type=TRAIN base=5 period=60Hz dur=2s");
  Serial.println("");
  Serial.println("  ARM <slot>");
  Serial.println("    Arm a slot for RUN. (GAUSS computes samples here.)");
  Serial.println("");
  Serial.println("  RUN");
  Serial.println("    Run the ARMed slot. Prints the full slot definition (same as SHOW) then 'OK RUN'.");
  Serial.println("");
  Serial.println("  STOP");
  Serial.println("    Abort immediately. Outputs grounded; DOUT forced LOW.");
  Serial.println("");
  Serial.println("Persistence:");
  Serial.println("  SAVE   Save slots + DOUT settings to EEPROM.");
  Serial.println("  LOAD   Load from EEPROM and DISARM.");
  Serial.println("");
  Serial.println("Erase (confirmation required):");
  Serial.println("  ERASE slot=<n>");
  Serial.println("  ERASE ALL");
  Serial.println("  Y / N");
  Serial.println("");
  Serial.println("Triggering:");
  Serial.println("  TRIG in=<0|1> edge=<RISE|FALL> action=<ARM|RUN> slot=<n>");
  Serial.println("  TRIGOFF in=<0|1>");
  Serial.println("");
  Serial.println("DOUT (event marker to Intan):");
  Serial.println("  DOUT enabled=<0|1> width=<...>");
  Serial.println("    One 3.3V pulse at stimulus onset. Width is user-controlled; no 200ms minimum is enforced.");
  Serial.println("    Uses GPIO10 header (Teensy pin 15).");
  Serial.println("");
}

// ---------------- DOUT command output ----------------
static void dout_print() {
  Serial.print("OK DOUT enabled=");
  Serial.print(dout_enabled ? 1 : 0);
  Serial.print(" pin=GPIO10(teensy15) width=");
  print_time_compact(dout_width_us);
  Serial.println();
}

// ---------------- Trigger ISRs ----------------
// NOTE (Arduino preprocessor): avoid custom types in function prototypes.
// We use explicit handlers for each trigger input instead of passing TriggerMap*.

static inline void trigger0_handle() {
  if (!trig0.enabled) return;
  int s = trig0.slot;
  if (s < 0 || s >= SLOT_COUNT) return;
  if (trainRunning || eventRunning) return;

  if (trig0.action == 0) arm_slot(s, true);
  else {
    if (!arm_slot(s, true)) return;
    run_armed();
  }
}

static inline void trigger1_handle() {
  if (!trig1.enabled) return;
  int s = trig1.slot;
  if (s < 0 || s >= SLOT_COUNT) return;
  if (trainRunning || eventRunning) return;

  if (trig1.action == 0) arm_slot(s, true);
  else {
    if (!arm_slot(s, true)) return;
    run_armed();
  }
}

void trig0_isr() { trigger0_handle(); }
void trig1_isr() { trigger1_handle(); }

// ---------------- Boot banner ----------------

static void print_boot_banner() {
  Serial.println("Booting StimulusJimulus on Teensy 3.5");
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

  Serial.print("DOUT: enabled=");
  Serial.print(dout_enabled ? 1 : 0);
  Serial.print(" pin=GPIO10(teensy15) width=");
  print_time_compact(dout_width_us);
  Serial.println();

  Serial.println("type HELP for a list of commands");
  Serial.println("Ready to go!");
}

// ---------------- setup/loop ----------------
void setup() {
  Serial.begin(256000);
  delay(100);

  Stimjim.begin();

  pinMode(LED0, OUTPUT);
  pinMode(LED1, OUTPUT);
  digitalWriteFast(LED0, LOW);
  digitalWriteFast(LED1, LOW);

  pinMode(DOUT_PIN, OUTPUT);
  digitalWriteFast(DOUT_PIN, LOW);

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
  stop_all(true);

  print_boot_banner();
}

void loop() {
  led_service();

  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') continue;

    if (c == '\n') {
      lineBuf[lineLen] = 0;
      lineLen = 0;

      // trim leading spaces
      char lineWork[512];
      strncpy(lineWork, lineBuf, sizeof(lineWork)-1);
      lineWork[sizeof(lineWork)-1] = 0;
      char* p = lineWork;
      while (*p==' ' || *p=='\t') p++;
      if (*p == 0) continue;

      // Y/N for pending prompts
      if ((streq(p,"Y") || streq(p,"y")) && pendingKind != PEND_NONE) { apply_pending_yes(); continue; }
      if ((streq(p,"N") || streq(p,"n")) && pendingKind != PEND_NONE) { apply_pending_no(); continue; }

      // tokenize
      char cmdCopy[512];
      strncpy(cmdCopy, p, sizeof(cmdCopy)-1);
      cmdCopy[sizeof(cmdCopy)-1]=0;
      char* toks[96];
      int nt = tokenize(cmdCopy, toks, 96);
      if (nt <= 0) continue;

      // block commands if pending confirm
      if (pendingKind != PEND_NONE) {
        Serial.println("ERR code=PENDING msg=\"respond Y or N to confirmation\"");
        continue;
      }

      // -------- commands --------
      if (streq(toks[0],"HELP")) { print_help_verbose(); continue; }
      if (streq(toks[0],"LIST")) { list_filled(); continue; }
      if (streq(toks[0],"SHOW") && nt>=2) { show_slot(atoi(toks[1])); continue; }
      if (streq(toks[0],"ARM") && nt>=2) { arm_slot(atoi(toks[1])); continue; }
      if (streq(toks[0],"RUN")) { run_armed(); continue; }
      if (streq(toks[0],"STOP")) { stop_all(true); Serial.println("OK STOP"); continue; }
      if (streq(toks[0],"SAVE")) { eeprom_save(); continue; }
      if (streq(toks[0],"LOAD")) { eeprom_load(false); armedSlot=-1; gaussArmed=false; Serial.println("OK DISARM"); continue; }

      if (streq(toks[0],"DOUT")) {
        int enabled_set = -1;
        uint32_t w = 0;
        for (int i=1;i<nt;i++){
          const char* k; const char* v;
          if (!split_kv(toks[i], &k, &v)) continue;
          if (strncmp(k,"enabled=",8)==0) enabled_set = atoi(v);
          else if (strncmp(k,"width=",6)==0) parse_time_us(v, &w);
        }
        if (enabled_set != -1) dout_enabled = (enabled_set ? true : false);
        if (w) { dout_width_us = w; }
        dout_print();
        continue;
      }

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
        if (nt < 2) { Serial.println("ERR DEF code=BAD_ARG msg=\"use DEF slot=<n> type=<SQUARE|BIPHASIC_SQUARE|GAUSS|TRAIN> ...\""); continue; }

        // Preferred syntax:
        //   DEF slot=<n> type=SQUARE ...
        //   DEF slot=<n> type=BIPHASIC_SQUARE ...
        //   DEF slot=<n> type=GAUSS ...
        //   DEF slot=<n> type=TRAIN base=<waveSlot> ...
        // Legacy aliases still parse but are not advertised:
        //   DEF WAVE ...
        //   DEF TRAIN ...
        int argStart = 1;
        bool legacyTrain = false;
        const char* type = nullptr;
        if (streq(toks[1],"WAVE")) {
          argStart = 2;
        } else if (streq(toks[1],"TRAIN")) {
          argStart = 2;
          legacyTrain = true;
          type = "TRAIN";
        }

        int slot=-1;
        uint8_t chMask=0;
        uint8_t mode=0;
        bool modeSeen=false;
        bool modeOk=false;

        const char* ampStr=nullptr;
        const char* widthStr=nullptr;
        const char* durStr=nullptr;
        const char* dtStr=nullptr;
        const char* sigmaStr=nullptr;
        const char* voStr=nullptr;

        const char* amp1Str=nullptr;
        const char* dur1Str=nullptr;
        const char* gapStr=nullptr;
        const char* amp2Str=nullptr;
        const char* dur2Str=nullptr;

        int base=-1;
        const char* periodStr=nullptr;
        uint32_t count=0;

        int dout_override = -1; // -1 inherit, 0 off, 1 on
        uint32_t dout_w_us = 0;

        for (int i=argStart;i<nt;i++){
          const char* k; const char* v;
          if (!split_kv(toks[i], &k, &v)) continue;
          if (strncmp(k,"slot=",5)==0) slot=atoi(v);
          else if (strncmp(k,"type=",5)==0 && !legacyTrain) type=v;
          else if (strncmp(k,"ch=",3)==0) chMask=parse_chmask(v);
          else if (strncmp(k,"mode=",5)==0) { modeSeen=true; modeOk=parse_mode_vi(v,&mode); }
          else if (strncmp(k,"amp=",4)==0) ampStr=v;
          else if (strncmp(k,"width=",6)==0) widthStr=v;
          else if (strncmp(k,"dur=",4)==0) durStr=v;
          else if (strncmp(k,"dt=",3)==0) dtStr=v;
          else if (strncmp(k,"sigma=",6)==0) sigmaStr=v;
          else if (strncmp(k,"vo=",3)==0) voStr=v;
          else if (strncmp(k,"amp1=",5)==0) amp1Str=v;
          else if (strncmp(k,"dur1=",5)==0) dur1Str=v;
          else if (strncmp(k,"gap=",4)==0) gapStr=v;
          else if (strncmp(k,"amp2=",5)==0) amp2Str=v;
          else if (strncmp(k,"dur2=",5)==0) dur2Str=v;
          else if (strncmp(k,"base=",5)==0) base=atoi(v);
          else if (strncmp(k,"period=",7)==0) periodStr=v;
          else if (strncmp(k,"freq=",5)==0) periodStr=v;
          else if (strncmp(k,"count=",6)==0) parse_uint32_dec(v,&count);
          else if (strncmp(k,"dout=",5)==0) dout_override = atoi(v) ? 1 : 0;
          else if (strncmp(k,"dout_width=",11)==0) parse_time_us(v, &dout_w_us);
        }

        if (slot<0 || slot>=SLOT_COUNT) { Serial.println("ERR DEF code=RANGE msg=\"slot out of range\""); continue; }
        if (!type) { Serial.println("ERR DEF code=BAD_ARG msg=\"type required\""); continue; }

        // ---- type=TRAIN ----
        if (streq(type,"TRAIN")) {
          if (base<0 || base>=SLOT_COUNT) { Serial.println("ERR DEF code=BAD_ARG msg=\"base required\""); continue; }
          if (!periodStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"period or freq required\""); continue; }

          uint32_t period_us=0;
          if (!parse_time_us(periodStr,&period_us)) {
            double hz=0.0;
            if (parse_freq_hz(periodStr,&hz)) period_us = (uint32_t)llround(1000000.0 / hz);
            else { Serial.println("ERR DEF code=BAD_UNIT msg=\"period like 16.666ms or freq like 60Hz\""); continue; }
          }

          uint32_t train_dur_us=0;
          if (durStr) {
            if (!parse_time_us(durStr,&train_dur_us) || train_dur_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"dur like 2s\""); continue; }
          }
          if (count==0 && train_dur_us==0) { Serial.println("ERR DEF code=BAD_ARG msg=\"provide dur or count\""); continue; }

          def_train(slot,(uint8_t)base,period_us,train_dur_us,count,dout_override,dout_w_us);
          continue;
        }

        // ---- waveform types ----
        if (chMask==0) { Serial.println("ERR DEF code=BAD_ARG msg=\"ch required\""); continue; }
        if (!modeSeen || !modeOk) { Serial.println("ERR DEF code=BAD_ARG msg=\"mode=<V|I> required\""); continue; }

        if (streq(type,"SQUARE")) {
          if (!ampStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"amp required\""); continue; }
          if (!widthStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"width required\""); continue; }
          uint32_t width_us=0;
          if (!parse_time_us(widthStr,&width_us) || width_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"width like 200us|1ms|0.5s\""); continue; }
          int32_t amp=0;
          if (mode==0) { if (!parse_voltage_mV(ampStr,&amp)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp for mode=V like 1000mV or 1V\""); continue; } }
          else { if (!parse_current_uA(ampStr,&amp)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp for mode=I like 200uA or 0.2mA\""); continue; } }
          def_wave_square(slot,chMask,mode,amp,width_us,dout_override,dout_w_us);
          continue;
        }

        if (streq(type,"BIPHASIC_SQUARE") || streq(type,"BIPHASIC")) {
          if (!amp1Str || !dur1Str || !gapStr || !amp2Str || !dur2Str) {
            Serial.println("ERR DEF code=BAD_ARG msg=\"amp1, dur1, gap, amp2, dur2 required\"");
            continue;
          }
          uint32_t dur1_us=0, gap_us=0, dur2_us=0;
          if (!parse_time_us(dur1Str,&dur1_us) || dur1_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"dur1 like 200us\""); continue; }
          if (!parse_time_us(gapStr,&gap_us)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"gap like 50us or 0us\""); continue; }
          if (!parse_time_us(dur2Str,&dur2_us) || dur2_us==0) { Serial.println("ERR DEF code=BAD_UNIT msg=\"dur2 like 200us\""); continue; }
          int32_t amp1=0, amp2=0;
          if (mode==0) {
            if (!parse_voltage_mV(amp1Str,&amp1)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp1 for mode=V like 1000mV or 1V\""); continue; }
            if (!parse_voltage_mV(amp2Str,&amp2)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp2 for mode=V like -1000mV or -1V\""); continue; }
          } else {
            if (!parse_current_uA(amp1Str,&amp1)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp1 for mode=I like 100uA\""); continue; }
            if (!parse_current_uA(amp2Str,&amp2)) { Serial.println("ERR DEF code=BAD_UNIT msg=\"amp2 for mode=I like -100uA\""); continue; }
          }
          def_wave_biphasic_square(slot,chMask,mode,amp1,dur1_us,gap_us,amp2,dur2_us,dout_override,dout_w_us);
          continue;
        }

        if (streq(type,"GAUSS")) {
          if (!ampStr) { Serial.println("ERR DEF code=BAD_ARG msg=\"amp required\""); continue; }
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
          def_wave_gauss(slot,chMask,mode,dur_us,dt_us,amp,vo,sigma_us,dout_override,dout_w_us);
          continue;
        }

        Serial.println("ERR DEF code=BAD_ARG msg=\"unknown type\"");
        continue;
      }

      Serial.println("ERR code=UNKNOWN msg=\"unknown command (type HELP)\"");
      continue;

    } else {
      if (lineLen < (int)sizeof(lineBuf)-1) lineBuf[lineLen++] = c;
    }
  }
}
