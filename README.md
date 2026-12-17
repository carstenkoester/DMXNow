# DMXNow protocol and library

**This is a draft and work-in-progress impmementation!**

DMX transmission using the ESP8266/ESP32 [ESP-Now](https://www.espressif.com/en/solutions/low-power-solutions/esp-now) protocol

This library requires Arduino ESP32 board library v3.3.0 or later in order to support large ESP-NOW v2 packet size (ESP32 [Issue #11261](https://github.com/espressif/arduino-esp32/issues/11261) and [PR #11524](https://github.com/espressif/arduino-esp32/pull/11524>)).

## Packet format

This library leverages [ESP-Now Version 2.0](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html#frame-format) which supports up to 1470-byte packet size, in order to encapsulate an entire universe of DMX data. Older versions of ESP-Now supported a maximum of 250 bytes and require fragmenting a DMX buffer.

This protocol is designed to be able to carry an entire payload, but at the same time, flexible enough to carry only a subset of the payload (ie. a smaller number of DMX slots) if desired.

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

##### Magic String (Protocol Identifier)

24-bit, always [0x44, 0x6D, 0x58, 0x4E] which is equivalent to ASCII `DmXN`.

#### Version identifier

8-bit. Currently always version 0x01.

#### Priority

8-bit. Vaguely inspired by E1.31, a future version of this protocol may consider scenarios where multiple transmitters exist on the network, and receivers may chose one source over another based on the priority value. At of now, the priority value SHOULD be at a fixed value of 100.

#### DMX Universe ID

16-bit. Similar to E1.31 (sACN), Universe numbers between 64000 and 65535 are reserved.

#### Sequence Number

16-bit. To detect duplicate, lost, or out-of-order packets.

Sequence numbering happens per-source (obviously) and per-universe. That is, a source transmitting multiple universes in parallel would maintain separate sequence numbers for each universe it transmits.

Also, sequence numbering happens for individual transmissions, regardless of segmentation (see below). If a 513-byte DMX buffer is split into multiple segments for transmission, then each segment will increment the transmission's sequence number.

#### Type

8-bit. Indicates the type of payload.

In a future version, the remainder of the packet may differ depending on the type. Currently, a single type value is supported:

Type 0x00: DMX data packet

Potential future uses could be other packet types for universe discovery, synchronization purposes, or to disseminate control or administrative data such as source names, starting/stopping of streams to indicate to receivers that they may go into "sleep" mode, etc.

#### Flags

8-bit bit mask

  - `RST` (`RESET`), 0x01: Reset. This shall be set on the first ten (10) packets after a transmitter has restarted or otherwise reset its transmit sequence number. Upon receipt of a packet containing this bit set, a receiver shall ignore any sequence number errors and re-synchronize its expected receive sequence number to the sequence number received.

  - `NEW`, 0x02: New payload. A receiver MUST set this bit to 1 if the contents of the DMX buffer differ from a previous transmission for this same universe and segment, or if it is unknown (ie. if the transmitter did not compare or analyze whether the payload differs from a previous transmission). A transmitter MAY set this bit to 0 if this is a periodic re-transmission of a previously sent payload. A receiver MAY chose to ignore processing of a packet that has the `NEW` bit set to 0.



#### Offset

The offset into the DMX buffer including the start code.

For a full buffer transmission, this value would be zero.

#### Length

The number of bytes of DMX payload. The maximum size is 513 bytes for a full buffer of start code followed by 512 DMX slots.


### PHY rate

The transmitter sends at 802.11b 11 Mbps by default (`DMXNow_Transmitter::setPhyRate()` changes
it; call it before or after `begin()`). Receivers accept any rate. Measured on a busy 2.4 GHz
channel, OFDM rates (802.11g, HT) lost about 2-3% of packets and the 802.11b rates 0-0.7%.
A full-universe packet takes ~0.51 ms of air at 11 Mbps (HT20 MCS1 SGI: ~0.36 ms).

The bundled transmitter sketch (`transmitter/`) selects the rate with the BLEConfig item
"PHY Rate Index" (default 3). A change applies immediately.

**Recommended:** **3** (11 Mbps) normally. **0-2** trade airtime for robustness: try them when
receivers are far away or behind bodies and scenery, and few other transmitters share the channel.
The OFDM rates (4-27) are there for experiments.

Airtime is calculated for one full-universe packet (529 bytes of DMXNow). "Air @ 44 pps" is the
share of the channel one transmitter uses during a fast fade; idle keepalives (4 pps) use a tenth
of that. Loss was measured on one busy channel at 1 m (3 x 400 packets per rate, rates
interleaved); it shows the relative behaviour, not what a venue will see.

| Index | Rate | Airtime | Air @ 44 pps | Loss measured | Notes |
|---|---|---|---|---|---|
| 0 | 802.11b 1 Mbps (DSSS, long preamble) | 4.77 ms | 21% | 0.00% | Most robust, longest reach. **Recommended for range** |
| 1 | 802.11b 2 Mbps (DSSS) | 2.38 ms | 10.5% | 0.25% | **Recommended for range** |
| 2 | 802.11b 5.5 Mbps (CCK) | 0.93 ms | 4.1% | 0.25% | **Recommended for range** |
| **3** | **802.11b 11 Mbps (CCK)** | **0.51 ms** | **2.3%** | **0.67%** | **Default, recommended** |
| 4 | 802.11g 6 Mbps (OFDM) | 0.79 ms | 3.5% | 2.5% | |
| 5 | 802.11g 9 Mbps | 0.53 ms | 2.3% | | |
| 6 | 802.11g 12 Mbps | 0.40 ms | 1.8% | 2.2% | |
| 7 | 802.11g 18 Mbps | 0.28 ms | 1.2% | | |
| 8 | 802.11g 24 Mbps | 0.21 ms | 0.9% | 2.8% | |
| 9 | 802.11g 36 Mbps | 0.15 ms | 0.7% | | |
| 10 | 802.11g 48 Mbps | 0.12 ms | 0.5% | | |
| 11 | 802.11g 54 Mbps | 0.11 ms | 0.5% | ~100% | **Do not use**: the ESP32 receiver decoded nothing, even at 1 m (MCS7, a denser modulation, works) |
| 12 | HT20 MCS0 | 0.74 ms | 3.3% | 2.1% | |
| 13 | HT20 MCS1 | 0.39 ms | 1.7% | 2.2% | |
| 14 | HT20 MCS2 | 0.27 ms | 1.2% | | |
| 15 | HT20 MCS3 | 0.22 ms | 1.0% | 2.2% | |
| 16 | HT20 MCS4 | 0.16 ms | 0.7% | | |
| 17 | HT20 MCS5 | 0.13 ms | 0.6% | | |
| 18 | HT20 MCS6 | 0.12 ms | 0.5% | | |
| 19 | HT20 MCS7 | 0.11 ms | 0.5% | see note | Needs the strongest signal of all; not recommended |
| 20 | HT20 MCS0, short GI | 0.67 ms | 3.0% | | |
| 21 | HT20 MCS1, short GI | 0.36 ms | 1.6% | 2.3% | Default before 11 Mbps |
| 22 | HT20 MCS2, short GI | 0.25 ms | 1.1% | | |
| 23 | HT20 MCS3, short GI | 0.20 ms | 0.9% | | |
| 24 | HT20 MCS4, short GI | 0.14 ms | 0.6% | | |
| 25 | HT20 MCS5, short GI | 0.12 ms | 0.5% | | |
| 26 | HT20 MCS6, short GI | 0.11 ms | 0.5% | | |
| 27 | HT20 MCS7, short GI | 0.10 ms | 0.4% | | As 19 |

Every OFDM rate lost about the same (2-3%) regardless of its modulation, while 802.11b loss grew
with the rate: the losses were not caused by a weak signal. MCS7 lost 66-88% in the loss runs,
but those were disturbed by receiver restarts; a later short check at 1 m received every packet. Higher OFDM rates need a cleaner,
stronger signal still, so expect them to get worse with distance before the 802.11b ones do.

### Receiver

A receiver shall discard a received packet if:

- The packet does not start with the magic string "DmXN". This SHOULD not be considered an error, as the packet may be a legitimate packet of a different transmission happening in ESP-Now. This MAY be counted as an "Unsupported protocol" condition.

- The version number is not supported. A receiver MAY choose to support multiple versions and differentiate receive packet processing based on this version.

- The packet is not on a supported universe

- The reserved fields are anything other than 0x00.

The library's receiver (`dmxnow_check_packet()` in `DMXNow_Packet.h`) also discards a packet
that is shorter than the 16-byte header, has a type other than 0x00, has reserved flag bits
set, has a length of 0 or longer than the bytes received, has offset + length beyond 513
(start code + 512 slots), or, at offset 0, a start code other than 0x00 (null start code).


## WiFi channel

Transmitter and receivers must use the same WiFi channel. `DMXNow_Transmitter::setChannel()` moves
a running transmitter to another channel. The bundled transmitter sketch (`transmitter/`) keeps
its channel as a BLEConfig item ("Wifi Channel", configurable for 60 s after boot) and applies a
change immediately. Pick the channel per venue: on the bench, a nearby device reserving channel
11 for 31 ms every 102.4 ms (CTS-to-self) delayed ~35% of packets by up to 31 ms; on a quiet
channel the 95th-percentile delay was ~10 ms.

## References

Other DMX over ESP-Now libraries:

  - <https://github.com/Blinkinlabs/esp-now-dmx>
  - <https://github.com/kripton/DMXoverNOW>

## License

The library is licensed under the [Mozilla Public License 2.0](LICENSE) (MPL-2.0): use it in
any project, open source or not. If you distribute changed versions of the library's own files,
those files stay under the MPL.
