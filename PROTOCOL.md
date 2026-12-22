# DMXNow protocol, version 1

Copyright (c) 2024-2026 Carsten Koester.

This specification is licensed under the [Creative Commons Attribution 4.0 International
License (CC BY 4.0)](https://creativecommons.org/licenses/by/4.0/). Anyone may implement the
protocol it describes, in software or hardware, under any license, without asking or paying.
The DMXNow library that implements it has its own license (see [LICENSE](LICENSE)).

DMXNow carries DMX512 data over [ESP-NOW](https://www.espressif.com/en/solutions/low-power-solutions/esp-now),
Espressif's connectionless WiFi frame protocol. The key words MUST, SHOULD and MAY are used as
in RFC 2119.

## Transport

- DMXNow uses [ESP-NOW version 2.0](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html#frame-format),
  which carries up to 1470 bytes per frame: one frame holds an entire universe. ESP-NOW version
  1.0 carried at most 250 bytes and would need a universe to be split into segments.
- A transmitter sends to the broadcast address (ff:ff:ff:ff:ff:ff). ESP-NOW broadcast frames
  are not acknowledged or retried: a receiver can miss frames, and the protocol is designed so
  that a missed frame is corrected by the next one.
- Transmitter and receivers MUST use the same WiFi channel. The protocol does not select or
  announce a channel: it is configured on each device, or a receiver finds it by scanning the
  channels for its transmitter's packets.
- A transmitter MAY send at any PHY rate. Receivers SHOULD accept any rate.

## Packet format

A packet is a 16-byte header followed by the payload. Multi-byte fields are unsigned integers
in **little-endian** byte order (the native order of the ESP32).

```
    0                   1                   2                   3
    0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
   |               Magic String (Protocol Identifier)              |
   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
   |     Version     |   Priority   |        DMX Universe ID       |
   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
   |                               |                 | | | | | |N|R|
   |         Sequence Number       |      Type       | | | | | |E|S|
   |                               |                 | | | | | |W|T|
   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
   |            Offset             |            Length             |
   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
   |                   Payload (max. 513 bytes)                    |
   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

| Byte | Size | Field |
|---|---|---|
| 0 | 4 | Magic string |
| 4 | 1 | Version |
| 5 | 1 | Priority |
| 6 | 2 | DMX universe ID |
| 8 | 2 | Sequence number |
| 10 | 1 | Type |
| 11 | 1 | Flags |
| 12 | 2 | Offset |
| 14 | 2 | Length |
| 16 | Length | Payload |

The protocol can carry an entire universe in one packet, but also only a part of it (a smaller
number of DMX slots, see Offset and Length).

### Magic string (protocol identifier)

4 bytes, always 0x44, 0x6D, 0x58, 0x4E: ASCII `DmXN`.

### Version

8 bits. This document describes version 0x01.

### Priority

8 bits. Loosely inspired by E1.31 (sACN): a future version of this protocol may handle several
transmitters on one network, and receivers may choose one source over another based on the
priority. For now, a transmitter SHOULD send a fixed priority of 100.

### DMX universe ID

16 bits. As in E1.31 (sACN), universe numbers 64000 to 65535 are reserved.

### Sequence number

16 bits, to detect duplicate, lost or out-of-order packets.

Sequence numbers are kept per source and per universe: a source transmitting several universes
keeps a separate sequence number for each of them.

The sequence number counts transmissions, regardless of segmentation: if a 513-byte DMX buffer
is split into several segments, each segment increments the sequence number.

### Type

8 bits. The type of payload. A future version may define other types, and the rest of the
packet may differ by type. Only one type is defined:

- 0x00: DMX data packet.

Possible future types: universe discovery, synchronization, or control and administrative data
such as source names, or the start and end of a stream (so that receivers may go to sleep).

### Flags

8-bit bit mask:

- `RST` (reset), 0x01: set on the first ten (10) packets after a transmitter has restarted or
  otherwise reset its sequence number. On a packet with this bit set, a receiver ignores any
  sequence number error and resynchronizes its expected sequence number to the one received.
- `NEW`, 0x02: new payload. A transmitter MUST set this bit to 1 if the payload differs from
  its previous transmission for the same universe and segment, or if it does not know (it did
  not compare the payloads). A transmitter MAY set this bit to 0 on a periodic repetition of a
  payload it sent before. A receiver MAY skip processing a packet with `NEW` set to 0.

The other bits are reserved and MUST be 0.

### Offset

16 bits. The position of the first payload byte in the 513-byte DMX buffer, which starts with
the start code: offset 0 is the start code, offset n is DMX slot n. A full-universe
transmission has offset 0.

### Length

16 bits. The number of payload bytes. At most 513: the start code followed by 512 DMX slots.
Offset + length MUST NOT exceed 513.

### Payload

DMX data: at offset 0, the start code (0x00 for level data), then the slots.

## Receiving

A receiver MUST discard a packet if:

- it does not start with the magic string `DmXN`. This SHOULD NOT be treated as an error: the
  frame may be legitimate ESP-NOW traffic of another protocol. A receiver MAY count it as
  "unsupported protocol".
- its version is not supported. A receiver MAY support several versions and process packets
  according to their version.
- it is not for a universe the receiver listens to.
- a reserved field or reserved flag bit is not 0.

A receiver SHOULD also discard a packet that is shorter than the 16-byte header, has a type it
does not support, has a length of 0 or longer than the bytes received, or whose offset + length
exceeds 513.
