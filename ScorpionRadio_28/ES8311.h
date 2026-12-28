// Minimal ES8311 audio codec setup for playback (DAC -> speaker amp)
// Uses LovyanGFX's I2C helper on the same bus as the touch screen (SDA 16, SCL 15)
#pragma once
#include <LovyanGFX.hpp>

namespace ES8311 {
  constexpr uint8_t ADDR = 0x18;
  constexpr int PORT = 0;

  inline bool wr(uint8_t reg, uint8_t val) {
    return lgfx::i2c::writeRegister8(PORT, ADDR, reg, val, 0, 100000).has_value();
  }
  inline int rd(uint8_t reg) {
    auto r = lgfx::i2c::readRegister8(PORT, ADDR, reg, 100000);
    return r.has_value() ? r.value() : -1;
  }

  // MCLK must be 256 x sample rate (ESP32-audioI2S default) - works for 32k/44.1k/48k
  inline bool begin(int sda, int scl) {
    lgfx::i2c::init(PORT, sda, scl);
    int id1 = rd(0xFD), id2 = rd(0xFE);
    Serial.printf("ES8311 chip ID: %02X %02X (expect 83 11)\n", id1, id2);

    wr(0x00, 0x1F); delay(20); wr(0x00, 0x00);   // reset
    wr(0x45, 0x00);
    wr(0x01, 0x30); wr(0x02, 0x00); wr(0x03, 0x10); wr(0x16, 0x24);
    wr(0x04, 0x10); wr(0x05, 0x00); wr(0x0B, 0x00); wr(0x0C, 0x00);
    wr(0x10, 0x1F); wr(0x11, 0x7F);
    wr(0x00, 0x80);                               // power on, slave mode
    wr(0x01, 0x3F);                               // clock from MCLK pin, all clocks on
    // clock dividers for MCLK = 256fs
    wr(0x02, 0x00); wr(0x05, 0x00); wr(0x03, 0x10); wr(0x04, 0x10);
    wr(0x07, 0x00); wr(0x08, 0xFF); wr(0x06, 0x03);
    wr(0x13, 0x10); wr(0x1B, 0x0A); wr(0x1C, 0x6A);
    // I2S, 16-bit, in and out
    wr(0x09, 0x0C); wr(0x0A, 0x0C);
    // power up analogue + DAC
    wr(0x17, 0xBF); wr(0x0E, 0x02); wr(0x12, 0x00); wr(0x14, 0x1A);
    wr(0x0D, 0x01); wr(0x15, 0x40); wr(0x37, 0x08); wr(0x45, 0x00);
    wr(0x32, 0xBF);   // DAC volume 0 dB (software volume does the rest)
    wr(0x31, 0x00);   // unmute
    return id1 == 0x83;
  }
}
