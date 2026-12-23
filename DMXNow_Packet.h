// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

/*
  DMXNow_Packet.h - DMXNow packet layout and receive-side checks (see PROTOCOL.md).
  Kept free of Arduino dependencies so it can be unit tested natively (test/).
*/
#ifndef DMXNow_Packet_h
#define DMXNow_Packet_h

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
#error "DMXNow packets are little-endian; this code reads them in host byte order"
#endif

#define DMXNOW_HEADER_SIZE   16
#define DMXNOW_MAX_PAYLOAD  513   // Start code + 512 slots
#define DMXNOW_DMX_SLOTS    512
#define DMXNOW_VERSION        1
#define DMXNOW_TYPE_DMX    0x00   // Type 0: DMX data (the only type defined so far)
#define DMXNOW_START_CODE  0x00   // Null start code: dimmer/level data

typedef union {
  uint8_t magic_char[4];
  uint32_t magic;
} dmxnow_magic_t;

const dmxnow_magic_t dmxnow_magic = {{0x44, 0x6D, 0x58, 0x4E}};  // "DmXN"

enum class dmxnow_flag_t : uint8_t {
  DMXNOW_FLAG_NONE          = 0x00,
  DMXNOW_FLAG_RESET         = 0x01,
  DMXNOW_FLAG_NEW           = 0x02,
};
#define DMXNOW_FLAGS_DEFINED  0x03  // Other flag bits are reserved and must be 0

inline dmxnow_flag_t operator&(dmxnow_flag_t lhs, dmxnow_flag_t rhs) { return static_cast<dmxnow_flag_t> (static_cast<uint8_t>(lhs) & static_cast<uint8_t>(rhs)); };
inline dmxnow_flag_t operator|(dmxnow_flag_t lhs, dmxnow_flag_t rhs) { return static_cast<dmxnow_flag_t> (static_cast<uint8_t>(lhs) | static_cast<uint8_t>(rhs)); };

#define DMXNOW_RESET_PACKETS  10  // A transmitter sets RST on this many packets after a (re)start

// Header fields, in wire order. Packed, so the layout is the wire layout on any compiler.
#define DMXNOW_HEADER_FIELDS \
    dmxnow_magic_t magic;      /* "DmXN" */ \
    uint8_t version; \
    uint8_t priority; \
    uint16_t universe; \
    uint16_t sequence; \
    uint8_t type; \
    dmxnow_flag_t flags; \
    uint16_t offset;           /* Position of payload[0] in the 513-byte buffer, 0 = start code */ \
    uint16_t length;           /* Payload bytes */

typedef struct __attribute__((packed)) {
  DMXNOW_HEADER_FIELDS
} dmxnow_header_t;

typedef struct __attribute__((packed)) {
  DMXNOW_HEADER_FIELDS
  uint8_t payload[DMXNOW_MAX_PAYLOAD];
} dmxnow_packet_t;

static_assert(sizeof(dmxnow_header_t) == DMXNOW_HEADER_SIZE, "DMXNow header must be 16 bytes");
static_assert(offsetof(dmxnow_packet_t, payload) == DMXNOW_HEADER_SIZE, "DMXNow payload must start at byte 16");
static_assert(sizeof(dmxnow_packet_t) == DMXNOW_HEADER_SIZE + DMXNOW_MAX_PAYLOAD, "DMXNow packet must be 529 bytes");
static_assert(offsetof(dmxnow_header_t, universe) == 6 && offsetof(dmxnow_header_t, sequence) == 8 &&
              offsetof(dmxnow_header_t, offset) == 12 && offsetof(dmxnow_header_t, length) == 14,
              "DMXNow header field offsets must match PROTOCOL.md");

enum class dmxnow_check_t : uint8_t {
  OK = 0,
  TOO_SHORT,          // Shorter than the header
  BAD_MAGIC,          // Not DMXNow (may be other ESP-NOW traffic)
  BAD_VERSION,
  BAD_TYPE,           // Not a DMX data packet
  BAD_FLAGS,          // Reserved flag bits set
  BAD_LENGTH,         // length == 0, or longer than the bytes received
  BAD_RANGE,          // offset + length beyond start code + 512 slots
  BAD_START_CODE,     // Packet carries a non-zero start code (not level data)
  WRONG_UNIVERSE,     // Valid, but for another universe
};

// Check a received frame. On OK (and WRONG_UNIVERSE) *hdr holds the header. Never reads past
// data[len - 1].
inline dmxnow_check_t dmxnow_check_packet(const uint8_t* data, size_t len, uint16_t universe, dmxnow_header_t* hdr)
{
  if (data == nullptr || len < DMXNOW_HEADER_SIZE) {
    return dmxnow_check_t::TOO_SHORT;
  }
  memcpy(hdr, data, DMXNOW_HEADER_SIZE);
  if (hdr->magic.magic != dmxnow_magic.magic) {
    return dmxnow_check_t::BAD_MAGIC;
  }
  if (hdr->version != DMXNOW_VERSION) {
    return dmxnow_check_t::BAD_VERSION;
  }
  if (hdr->type != DMXNOW_TYPE_DMX) {
    return dmxnow_check_t::BAD_TYPE;
  }
  if (static_cast<uint8_t>(hdr->flags) & ~DMXNOW_FLAGS_DEFINED) {
    return dmxnow_check_t::BAD_FLAGS;
  }
  if (hdr->length == 0 || hdr->length > len - DMXNOW_HEADER_SIZE) {
    return dmxnow_check_t::BAD_LENGTH;
  }
  if ((uint32_t)hdr->offset + hdr->length > DMXNOW_MAX_PAYLOAD) {
    return dmxnow_check_t::BAD_RANGE;
  }
  if (hdr->offset == 0 && data[DMXNOW_HEADER_SIZE] != DMXNOW_START_CODE) {
    return dmxnow_check_t::BAD_START_CODE;
  }
  if (hdr->universe != universe) {
    return dmxnow_check_t::WRONG_UNIVERSE;
  }
  return dmxnow_check_t::OK;
}

// Copy the slots of a packet that passed dmxnow_check_packet() into a 512-slot buffer
// (dmxBuffer[0] = slot 1). Position 0 of the packet's range is the start code, which is
// not stored; position n is slot n. Returns true if that changed at least one slot.
inline bool dmxnow_apply_packet(uint8_t* dmxBuffer, const uint8_t* data, const dmxnow_header_t* hdr)
{
  const uint8_t* src = data + DMXNOW_HEADER_SIZE;
  unsigned int pos = hdr->offset;
  unsigned int count = hdr->length;
  if (pos == 0) {
    src++;
    count--;
    pos = 1;
  }
  if (count == 0 || memcmp(dmxBuffer + pos - 1, src, count) == 0) {
    return false;
  }
  memcpy(dmxBuffer + pos - 1, src, count);
  return true;
}

// Transmitter: flags for the next packet. *resetPacketsLeft starts at DMXNOW_RESET_PACKETS
// whenever the sequence number is (re)set; RST goes on that many packets.
inline dmxnow_flag_t dmxnow_tx_flags(bool changed, uint8_t* resetPacketsLeft)
{
  dmxnow_flag_t flags = changed ? dmxnow_flag_t::DMXNOW_FLAG_NEW : dmxnow_flag_t::DMXNOW_FLAG_NONE;
  if (*resetPacketsLeft > 0) {
    flags = flags | dmxnow_flag_t::DMXNOW_FLAG_RESET;
    (*resetPacketsLeft)--;
  }
  return flags;
}

// Receiver: true if a packet that passed dmxnow_check_packet() is a sequence gap. A packet with
// RST set never is: the receiver resynchronizes to it (set expected = sequence + 1 either way).
inline bool dmxnow_sequence_gap(const dmxnow_header_t* hdr, uint16_t expected)
{
  if ((hdr->flags & dmxnow_flag_t::DMXNOW_FLAG_RESET) != dmxnow_flag_t::DMXNOW_FLAG_NONE) {
    return false;
  }
  return hdr->sequence != expected;
}

#endif
