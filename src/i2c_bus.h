// SPDX-License-Identifier: MIT
// EST-S517-touch: one mutex for every I2C port 0 transaction.
//
// The touch sampler task reads the GT911 every 8 ms from its own task while the main loop still
// talks to the expander, the backlight, the codec, the battery ADC and the USB-C controller on the
// same pins. LovyanGFX drives the touch through lgfx::i2c (not Wire), so a shared TwoWire lock would
// not cover it: this is the one lock both sides take, and it covers the touch read too.
//
// The Arduino Wire API is not safe to interleave between two FreeRTOS tasks: a transaction that
// starts in one task and ends in the other is a bus error. Take this guard around the WHOLE
// beginTransmission/endTransmission (+ requestFrom/read) sequence, never around a delay().
#pragma once

namespace om {

void i2cBusLock();
void i2cBusUnlock();

class I2cBusGuard {
 public:
  I2cBusGuard() { i2cBusLock(); }
  ~I2cBusGuard() { i2cBusUnlock(); }
  I2cBusGuard(const I2cBusGuard&) = delete;
  I2cBusGuard& operator=(const I2cBusGuard&) = delete;
};

}  // namespace om
