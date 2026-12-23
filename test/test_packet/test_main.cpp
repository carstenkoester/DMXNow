// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

// Native unit tests (Unity, no Arduino dependency): any host C++17 compiler plus Unity, or
// PlatformIO `pio test` in a project with a native env whose test dir points here.
#include <string.h>
#include <unity.h>

#include "DMXNow_Packet.h"

static uint8_t frame[DMXNOW_HEADER_SIZE + DMXNOW_MAX_PAYLOAD + 8];
static uint8_t dmx[DMXNOW_DMX_SLOTS + 16];  // 512 slots + guard bytes
static dmxnow_header_t hdr;

// Build a frame the way the transmitter does: offset 0, start code + 512 slots, slot n = n & 0xff.
static size_t build(uint16_t universe, uint16_t offset, uint16_t length) {
  memset(frame, 0, sizeof(frame));
  dmxnow_packet_t* p = (dmxnow_packet_t*)frame;
  p->magic = dmxnow_magic;
  p->version = 1;
  p->priority = 100;
  p->universe = universe;
  p->sequence = 1234;
  p->type = DMXNOW_TYPE_DMX;
  p->flags = dmxnow_flag_t::DMXNOW_FLAG_NEW;
  p->offset = offset;
  p->length = length;
  for (unsigned i = 0; i < length && i < DMXNOW_MAX_PAYLOAD; i++) {
    unsigned pos = offset + i;  // 0 = start code
    p->payload[i] = pos == 0 ? 0 : (uint8_t)pos;
  }
  return DMXNOW_HEADER_SIZE + length;
}

void setUp() { memset(dmx, 0xEE, sizeof(dmx)); }
void tearDown() {}

void test_wire_layout() {
  // "DmXN", v1, prio 100, universe 15 (LE), seq 1234 (LE), type 0, flags NEW, offset 0, length 513
  build(15, 0, 513);
  const uint8_t expect[16] = {0x44, 0x6D, 0x58, 0x4E, 1, 100, 15, 0, 0xD2, 0x04, 0, 2, 0, 0, 0x01, 0x02};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, frame, 16);
}

void test_full_frame_ok_and_applied() {
  size_t len = build(15, 0, 513);
  TEST_ASSERT_EQUAL(dmxnow_check_t::OK, dmxnow_check_packet(frame, len, 15, &hdr));
  TEST_ASSERT_EQUAL_UINT16(1234, hdr.sequence);
  dmxnow_apply_packet(dmx, frame, &hdr);
  TEST_ASSERT_EQUAL_HEX8(1, dmx[0]);          // slot 1
  TEST_ASSERT_EQUAL_HEX8(60, dmx[59]);        // slot 60
  TEST_ASSERT_EQUAL_HEX8(512 & 0xff, dmx[511]);
  TEST_ASSERT_EQUAL_HEX8(0xEE, dmx[512]);     // guard untouched
}

void test_wrong_universe() {
  size_t len = build(16, 0, 513);
  TEST_ASSERT_EQUAL(dmxnow_check_t::WRONG_UNIVERSE, dmxnow_check_packet(frame, len, 15, &hdr));
}

// Regression: len < 16 made (len - DMXNOW_HEADER_SIZE) wrap, and the header was read past the frame.
void test_short_frames() {
  build(15, 0, 513);
  for (size_t len = 0; len < DMXNOW_HEADER_SIZE; len++) {
    TEST_ASSERT_EQUAL(dmxnow_check_t::TOO_SHORT, dmxnow_check_packet(frame, len, 15, &hdr));
  }
  TEST_ASSERT_EQUAL(dmxnow_check_t::TOO_SHORT, dmxnow_check_packet(nullptr, 529, 15, &hdr));
}

void test_bad_magic_version_type_flags() {
  size_t len = build(15, 0, 513);
  frame[0] = 'X';
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_MAGIC, dmxnow_check_packet(frame, len, 15, &hdr));
  len = build(15, 0, 513); frame[4] = 2;
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_VERSION, dmxnow_check_packet(frame, len, 15, &hdr));
  len = build(15, 0, 513); frame[10] = 1;
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_TYPE, dmxnow_check_packet(frame, len, 15, &hdr));
  len = build(15, 0, 513); frame[11] = 0x04;
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_FLAGS, dmxnow_check_packet(frame, len, 15, &hdr));
  len = build(15, 0, 513); frame[11] = 0x03;  // RESET | NEW are defined
  TEST_ASSERT_EQUAL(dmxnow_check_t::OK, dmxnow_check_packet(frame, len, 15, &hdr));
}

// Regression: length == 0 made length - 1 wrap to 65535 in the memcpy.
void test_zero_length() {
  size_t len = build(15, 0, 0);
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_LENGTH, dmxnow_check_packet(frame, len, 15, &hdr));
}

void test_length_beyond_frame() {
  size_t len = build(15, 0, 513);
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_LENGTH, dmxnow_check_packet(frame, len - 1, 15, &hdr));
}

// Regression: offset + length was never checked against the 512-slot buffer.
void test_range() {
  size_t len = build(15, 500, 13);   // positions 500..512: last slot exactly
  TEST_ASSERT_EQUAL(dmxnow_check_t::OK, dmxnow_check_packet(frame, len, 15, &hdr));
  dmxnow_apply_packet(dmx, frame, &hdr);
  TEST_ASSERT_EQUAL_HEX8(0xEE, dmx[498]);           // slot 499 untouched
  TEST_ASSERT_EQUAL_HEX8(500 & 0xff, dmx[499]);     // slot 500
  TEST_ASSERT_EQUAL_HEX8(512 & 0xff, dmx[511]);     // slot 512
  TEST_ASSERT_EQUAL_HEX8(0xEE, dmx[512]);           // guard untouched
  len = build(15, 500, 14);          // one past slot 512
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_RANGE, dmxnow_check_packet(frame, len, 15, &hdr));
  len = build(15, 65535, 2);
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_RANGE, dmxnow_check_packet(frame, len, 15, &hdr));
}

void test_start_code() {
  size_t len = build(15, 0, 513);
  frame[DMXNOW_HEADER_SIZE] = 0xCC;  // RDM
  TEST_ASSERT_EQUAL(dmxnow_check_t::BAD_START_CODE, dmxnow_check_packet(frame, len, 15, &hdr));
  len = build(15, 0, 1);             // start code only: valid, changes nothing
  TEST_ASSERT_EQUAL(dmxnow_check_t::OK, dmxnow_check_packet(frame, len, 15, &hdr));
  dmxnow_apply_packet(dmx, frame, &hdr);
  TEST_ASSERT_EQUAL_HEX8(0xEE, dmx[0]);
}

void test_segment_without_start_code() {
  size_t len = build(15, 60, 5);     // slots 60..64, no start code in the packet
  TEST_ASSERT_EQUAL(dmxnow_check_t::OK, dmxnow_check_packet(frame, len, 15, &hdr));
  dmxnow_apply_packet(dmx, frame, &hdr);
  TEST_ASSERT_EQUAL_HEX8(0xEE, dmx[58]);
  TEST_ASSERT_EQUAL_HEX8(60, dmx[59]);
  TEST_ASSERT_EQUAL_HEX8(64, dmx[63]);
  TEST_ASSERT_EQUAL_HEX8(0xEE, dmx[64]);
}

void test_tx_flags_rst_on_first_packets() {
  uint8_t left = DMXNOW_RESET_PACKETS;
  // First 10 packets carry RST (keepalive or change), then only NEW for changes
  for (int i = 0; i < DMXNOW_RESET_PACKETS; i++) {
    bool changed = (i % 2) == 0;
    dmxnow_flag_t f = dmxnow_tx_flags(changed, &left);
    TEST_ASSERT_EQUAL_HEX8(changed ? 0x03 : 0x01, (uint8_t)f);
  }
  TEST_ASSERT_EQUAL(0, left);
  TEST_ASSERT_EQUAL_HEX8(0x02, (uint8_t)dmxnow_tx_flags(true, &left));
  TEST_ASSERT_EQUAL_HEX8(0x00, (uint8_t)dmxnow_tx_flags(false, &left));
  TEST_ASSERT_EQUAL(0, left);
}

void test_rst_frame_passes_check() {
  size_t len = build(15, 0, DMXNOW_MAX_PAYLOAD);
  ((dmxnow_packet_t*)frame)->flags = dmxnow_flag_t::DMXNOW_FLAG_RESET | dmxnow_flag_t::DMXNOW_FLAG_NEW;
  TEST_ASSERT_EQUAL(dmxnow_check_t::OK, dmxnow_check_packet(frame, len, 15, &hdr));
}

void test_sequence_gap() {
  dmxnow_header_t h = {};
  h.sequence = 7;
  h.flags = dmxnow_flag_t::DMXNOW_FLAG_NEW;
  TEST_ASSERT_FALSE(dmxnow_sequence_gap(&h, 7));
  TEST_ASSERT_TRUE(dmxnow_sequence_gap(&h, 8));     // duplicate / out of order
  TEST_ASSERT_TRUE(dmxnow_sequence_gap(&h, 5));     // lost packets
  h.sequence = 0;
  TEST_ASSERT_FALSE(dmxnow_sequence_gap(&h, 0));
  TEST_ASSERT_FALSE(dmxnow_sequence_gap(&h, (uint16_t)(65535 + 1)));  // wrap after 65535
  TEST_ASSERT_TRUE(dmxnow_sequence_gap(&h, 65535));
  // Transmitter restarted: sequence starts over with RST set, never a gap
  h.flags = dmxnow_flag_t::DMXNOW_FLAG_RESET;
  TEST_ASSERT_FALSE(dmxnow_sequence_gap(&h, 4321));
  h.flags = dmxnow_flag_t::DMXNOW_FLAG_RESET | dmxnow_flag_t::DMXNOW_FLAG_NEW;
  TEST_ASSERT_FALSE(dmxnow_sequence_gap(&h, 4321));
}

void test_apply_reports_changes() {
  uint8_t dmx[512] = {0};
  uint8_t frame[DMXNOW_HEADER_SIZE + 4] = {0};
  uint8_t* payload = frame + DMXNOW_HEADER_SIZE;
  dmxnow_header_t hdr = {};
  hdr.offset = 0;
  hdr.length = 4;                                        // start code and slots 1..3
  TEST_ASSERT_FALSE(dmxnow_apply_packet(dmx, frame, &hdr));   // all still 0
  payload[3] = 7;                                        // slot 3
  TEST_ASSERT_TRUE(dmxnow_apply_packet(dmx, frame, &hdr));
  TEST_ASSERT_EQUAL(7, dmx[2]);
  TEST_ASSERT_FALSE(dmxnow_apply_packet(dmx, frame, &hdr));   // the same packet again
  hdr.length = 1;                                        // only the start code
  payload[3] = 8;
  TEST_ASSERT_FALSE(dmxnow_apply_packet(dmx, frame, &hdr));
  hdr.offset = 3;                                        // slots 3..6
  hdr.length = 4;
  payload[0] = 7;
  payload[3] = 9;
  TEST_ASSERT_TRUE(dmxnow_apply_packet(dmx, frame, &hdr));
  TEST_ASSERT_EQUAL(9, dmx[5]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_wire_layout);
  RUN_TEST(test_full_frame_ok_and_applied);
  RUN_TEST(test_wrong_universe);
  RUN_TEST(test_short_frames);
  RUN_TEST(test_bad_magic_version_type_flags);
  RUN_TEST(test_zero_length);
  RUN_TEST(test_length_beyond_frame);
  RUN_TEST(test_range);
  RUN_TEST(test_start_code);
  RUN_TEST(test_segment_without_start_code);
  RUN_TEST(test_tx_flags_rst_on_first_packets);
  RUN_TEST(test_rst_frame_passes_check);
  RUN_TEST(test_sequence_gap);
  RUN_TEST(test_apply_reports_changes);
  return UNITY_END();
}
