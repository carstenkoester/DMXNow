// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

/*
  DMXNow_Slots.h - Bounds-checked reads and writes of a 512-slot DMX buffer.
  Kept free of Arduino dependencies so it can be unit tested natively (test/).
*/
#ifndef DMXNow_Slots_h
#define DMXNow_Slots_h

#include <stdint.h>
#include <string.h>

#define DMXNOW_SLOTS 512

// Value of DMX slot `address` (1..512, buf[0] = slot 1). Addresses outside 1..512 read 0.
inline uint8_t dmxnow_get_slot(const uint8_t* buf, unsigned int address)
{
  return (address >= 1 && address <= DMXNOW_SLOTS) ? buf[address - 1] : 0;
}

// Copy slots startAddress .. startAddress + length - 1 into out (length bytes). Bytes for
// addresses outside 1..512 are 0, so out is always fully written and buf never over-read.
inline void dmxnow_get_slots(const uint8_t* buf, unsigned int startAddress, unsigned int length, void* out)
{
  uint8_t* o = (uint8_t*)out;
  memset(o, 0, length);
  uint64_t first = startAddress < 1 ? 1 : startAddress;
  uint64_t last = (uint64_t)startAddress + length - 1;  // 64 bit: no wrap
  if (last > DMXNOW_SLOTS) {
    last = DMXNOW_SLOTS;
  }
  if (length == 0 || first > last) {
    return;
  }
  memcpy(o + (first - startAddress), buf + (first - 1), (size_t)(last - first + 1));
}

// Set DMX slot `address` (1..512) to value. Returns true if the slot changed; false for an
// unchanged value or an address outside 1..512 (nothing is written then).
inline bool dmxnow_set_slot(uint8_t* buf, unsigned int address, uint8_t value)
{
  if (address < 1 || address > DMXNOW_SLOTS || buf[address - 1] == value) {
    return false;
  }
  buf[address - 1] = value;
  return true;
}

// Copy length bytes from in into slots startAddress .. startAddress + length - 1. The whole
// range must lie within 1..512, otherwise nothing is written (no partial writes). Returns true
// if any slot changed.
inline bool dmxnow_set_slots(uint8_t* buf, unsigned int startAddress, unsigned int length, const void* in)
{
  // length <= 512 first, so DMXNOW_SLOTS + 1 - length cannot wrap.
  if (length == 0 || length > DMXNOW_SLOTS || startAddress < 1 || startAddress > DMXNOW_SLOTS + 1 - length) {
    return false;
  }
  if (memcmp(buf + (startAddress - 1), in, length) == 0) {
    return false;
  }
  memcpy(buf + (startAddress - 1), in, length);
  return true;
}

#endif
