// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

// Native unit tests (Unity, no Arduino dependency): any host C++17 compiler plus Unity, or
// PlatformIO `pio test` in a project with a native env whose test dir points here.
#include <limits.h>
#include <string.h>
#include <unity.h>

#include "DMXNow_Slots.h"

// 512 slots with guard bytes on both sides; slot n holds n & 0xff, guards 0xEE.
static uint8_t mem[4 + DMXNOW_SLOTS + 4];
static uint8_t* const buf = mem + 4;
static uint8_t out[600];

void setUp() {
  memset(mem, 0xEE, sizeof(mem));
  for (unsigned n = 1; n <= DMXNOW_SLOTS; n++) buf[n - 1] = (uint8_t)n;
  memset(out, 0x55, sizeof(out));
}
void tearDown() {}

void test_get_slot_in_range() {
  TEST_ASSERT_EQUAL_HEX8(1, dmxnow_get_slot(buf, 1));
  TEST_ASSERT_EQUAL_HEX8(60, dmxnow_get_slot(buf, 60));
  TEST_ASSERT_EQUAL_HEX8(512 & 0xff, dmxnow_get_slot(buf, 512));
}

// Regression: address 0 read buf[-1]; addresses > 512 read past the buffer.
void test_get_slot_out_of_range_reads_zero() {
  TEST_ASSERT_EQUAL_HEX8(0, dmxnow_get_slot(buf, 0));
  TEST_ASSERT_EQUAL_HEX8(0, dmxnow_get_slot(buf, 513));
  TEST_ASSERT_EQUAL_HEX8(0, dmxnow_get_slot(buf, 4278190140u));
  TEST_ASSERT_EQUAL_HEX8(0, dmxnow_get_slot(buf, UINT_MAX));
}

void test_get_slots_in_range() {
  dmxnow_get_slots(buf, 60, 5, out);
  const uint8_t expect[5] = {60, 61, 62, 63, 64};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, out, 5);
  TEST_ASSERT_EQUAL_HEX8(0x55, out[5]);  // nothing written past length
}

void test_get_slots_overlapping_end() {
  dmxnow_get_slots(buf, 510, 6, out);   // 510, 511, 512, then 3 x out of range
  const uint8_t expect[6] = {510 & 0xff, 511 & 0xff, 512 & 0xff, 0, 0, 0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, out, 6);
}

void test_get_slots_from_zero() {
  dmxnow_get_slots(buf, 0, 3, out);     // address 0 -> 0, then slots 1, 2
  const uint8_t expect[3] = {0, 1, 2};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, out, 3);
}

void test_get_slots_entirely_out_of_range() {
  dmxnow_get_slots(buf, 513, 4, out);
  const uint8_t zero[4] = {0, 0, 0, 0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(zero, out, 4);
  memset(out, 0x55, sizeof(out));
  dmxnow_get_slots(buf, UINT_MAX, 4, out);  // start + length wraps in 32 bit
  TEST_ASSERT_EQUAL_HEX8_ARRAY(zero, out, 4);
}

void test_get_slots_whole_universe_and_more() {
  dmxnow_get_slots(buf, 1, 600, out);   // e.g. a sketch asking for more than 512 slots
  TEST_ASSERT_EQUAL_HEX8_ARRAY(buf, out, DMXNOW_SLOTS);
  for (unsigned i = DMXNOW_SLOTS; i < 600; i++) TEST_ASSERT_EQUAL_HEX8(0, out[i]);
}

void test_get_slots_zero_length() {
  dmxnow_get_slots(buf, 1, 0, out);
  TEST_ASSERT_EQUAL_HEX8(0x55, out[0]);
}

// --- writes (transmitter side) ---

static uint8_t in[600];

static void expect_guards_untouched() {
  for (unsigned i = 0; i < 4; i++) {
    TEST_ASSERT_EQUAL_HEX8(0xEE, mem[i]);
    TEST_ASSERT_EQUAL_HEX8(0xEE, mem[4 + DMXNOW_SLOTS + i]);
  }
}

void test_set_slot_in_range() {
  TEST_ASSERT_TRUE(dmxnow_set_slot(buf, 1, 0xA1));
  TEST_ASSERT_TRUE(dmxnow_set_slot(buf, 512, 0xA2));
  TEST_ASSERT_EQUAL_HEX8(0xA1, buf[0]);
  TEST_ASSERT_EQUAL_HEX8(0xA2, buf[511]);
  expect_guards_untouched();
}

void test_set_slot_unchanged_returns_false() {
  TEST_ASSERT_FALSE(dmxnow_set_slot(buf, 60, 60));   // slot 60 already holds 60
}

// Regression: setValue(0, v) wrote the start code; addresses > 512 were the only check.
void test_set_slot_out_of_range_writes_nothing() {
  TEST_ASSERT_FALSE(dmxnow_set_slot(buf, 0, 0xA3));
  TEST_ASSERT_FALSE(dmxnow_set_slot(buf, 513, 0xA3));
  TEST_ASSERT_FALSE(dmxnow_set_slot(buf, UINT_MAX, 0xA3));
  expect_guards_untouched();
}

void test_set_slots_in_range() {
  memset(in, 0xB0, sizeof(in));
  TEST_ASSERT_TRUE(dmxnow_set_slots(buf, 60, 5, in));
  TEST_ASSERT_EQUAL_HEX8(59, buf[58]);       // slot 59 untouched
  for (unsigned a = 60; a < 65; a++) TEST_ASSERT_EQUAL_HEX8(0xB0, buf[a - 1]);
  TEST_ASSERT_EQUAL_HEX8(65, buf[64]);       // slot 65 untouched
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 60, 5, in));   // same values again: unchanged
}

void test_set_slots_whole_universe() {
  memset(in, 0xB1, sizeof(in));
  TEST_ASSERT_TRUE(dmxnow_set_slots(buf, 1, DMXNOW_SLOTS, in));
  TEST_ASSERT_EACH_EQUAL_HEX8(0xB1, buf, DMXNOW_SLOTS);
  expect_guards_untouched();
}

// Regression: startAddress 0 overwrote the start code; a large startAddress wrapped the
// 32-bit check (startAddress + length - 1 > 512) and memcpy wrote far outside the packet.
void test_set_slots_out_of_range_writes_nothing() {
  memset(in, 0xB2, sizeof(in));
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 0, 3, in));
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 510, 4, in));        // 510..513: partly outside
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 513, 1, in));
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 1, 513, in));
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, UINT_MAX, 2, in));   // wraps in 32 bit
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 2, UINT_MAX, in));
  TEST_ASSERT_FALSE(dmxnow_set_slots(buf, 1, 0, in));
  for (unsigned n = 1; n <= DMXNOW_SLOTS; n++) TEST_ASSERT_EQUAL_HEX8((uint8_t)n, buf[n - 1]);
  expect_guards_untouched();
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_get_slot_in_range);
  RUN_TEST(test_get_slot_out_of_range_reads_zero);
  RUN_TEST(test_get_slots_in_range);
  RUN_TEST(test_get_slots_overlapping_end);
  RUN_TEST(test_get_slots_from_zero);
  RUN_TEST(test_get_slots_entirely_out_of_range);
  RUN_TEST(test_get_slots_whole_universe_and_more);
  RUN_TEST(test_get_slots_zero_length);
  RUN_TEST(test_set_slot_in_range);
  RUN_TEST(test_set_slot_unchanged_returns_false);
  RUN_TEST(test_set_slot_out_of_range_writes_nothing);
  RUN_TEST(test_set_slots_in_range);
  RUN_TEST(test_set_slots_whole_universe);
  RUN_TEST(test_set_slots_out_of_range_writes_nothing);
  return UNITY_END();
}
