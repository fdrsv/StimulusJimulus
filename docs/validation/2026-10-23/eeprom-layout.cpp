// Extracted unchanged from the reviewed sketch on 2026-10-23.
// Sketch SHA-256: a4200e6a9957740346518cfd92ffd4a6b1dc14961b5299ed87ca20651b29f114
#include <stdint.h>
#include <avr/eeprom.h>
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

struct EepromHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t slotCount;
  uint32_t tableCrc;
  uint32_t bytes;
  uint8_t  valid;     // 0xA5
  uint8_t  reserved[7];
};


static_assert(sizeof(WaveSquare) == 12, "WaveSquare layout changed");
static_assert(sizeof(WaveBiphasicSquare) == 24, "WaveBiphasicSquare layout changed");
static_assert(sizeof(WaveGauss) == 32, "WaveGauss layout changed");
static_assert(sizeof(TrainSpec) == 16, "TrainSpec layout changed");
static_assert(sizeof(Slot) == 36, "Slot layout changed");
static_assert(sizeof(EepromHeader) == 24, "Header layout changed");
constexpr unsigned image_bytes = sizeof(EepromHeader) + 100*sizeof(Slot)
    + sizeof(uint8_t) + sizeof(uint32_t) + 100*sizeof(uint8_t) + 100*sizeof(uint32_t);
static_assert(E2END + 1 == 4096, "Target EEPROM capacity changed");
static_assert(image_bytes == 4129, "Image size changed");
static_assert(image_bytes - (E2END + 1) == 33, "Overflow changed");
