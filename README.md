# DMXNow protocol and library

DMX512 over the ESP32's [ESP-NOW](https://www.espressif.com/en/solutions/low-power-solutions/esp-now)
protocol: one broadcast packet carries a whole universe. The packet format is specified in
[PROTOCOL.md](PROTOCOL.md) (version 1).

DMXNow is part of [dmx-gadgets](https://github.com/carstenkoester/dmx-gadgets), wireless
DMX-controlled props for theater: look there for complete, buildable receivers and transmitters,
setup guides and measurements.

This library requires Arduino ESP32 board library v3.3.0 or later in order to support large ESP-NOW v2 packet size (ESP32 [Issue #11261](https://github.com/espressif/arduino-esp32/issues/11261) and [PR #11524](https://github.com/espressif/arduino-esp32/pull/11524)).

## What's in this library

- `DMXNowReceiver`: receives one universe, keeps a 512-slot DMX buffer, locks onto the first
  transmitter it hears that sends this universe. Reception counters (packets, invalid, sequence
  gaps, wrong universe) and the RSSI of the last packet (`rssi()`). It uses the WiFi driver and ESP-NOW directly, without
  Arduino's WiFi and ESP_NOW libraries: no IP stack is linked in, which leaves ~200 KB more room
  for the sketch (as long as the sketch itself does not use WiFi).
  Only one receiver object per device: ESP-NOW has a single receive callback.
- `DMXNowTransmitter`: sends one universe. Every change is sent at once (`setValue` /
  `setValues`), and the universe is repeated every 250 ms when nothing changes. It sends nothing
  before the first values are set. WiFi channel and PHY rate can be changed while running.
- [`examples/DMXNow-Transmitter/`](examples/DMXNow-Transmitter/): a complete transmitter: sACN (E1.31) from a lighting console
  over Ethernet in, DMXNow out. Runs on a Waveshare ESP32-S3-ETH (W5500). It also
  builds for the Olimex ESP32-POE-ISO, but that board is not suitable: the ESP32 generates its Ethernet
  clock, which is [unstable while WiFi is
  used](https://github.com/espressif/esp-idf/blob/master/examples/ethernet/README.md), and its Ethernet link
  sometimes drops. Universe, WiFi channel, PHY rate and an optional static IP address (DHCP
  otherwise) are set over Bluetooth LE. Needs the libraries
  [BLEConfig](https://github.com/carstenkoester/BLEConfig), sACN and (for the Waveshare) Ethernet.
- The packet format ([PROTOCOL.md](PROTOCOL.md)), with the parsing and checks in plain C++
  (`src/DMXNowPacket.h`, native unit tests in `test/`: `pio test -e native`).

## Usage

```cpp
#include <DMXNowReceiver.h>

DMXNowReceiver receiver;

void setup() {
  receiver.begin();                 // finds the WiFi channel; universe 1. Or: begin(channel, universe)
}

void loop() {
  analogWrite(LED_PIN, receiver.getValue(1));   // DMX address 1..512
}
```

```cpp
#include <DMXNowTransmitter.h>

DMXNowTransmitter transmitter;

void setup() {
  transmitter.begin(1, 1);          // WiFi channel, universe
}

void loop() {
  transmitter.setValue(1, analogRead(A0) / 16);   // sent at once when it changes
}
```

`hasNewValues()` returns true if a value has changed since the last call. To react to every packet
at once, set a callback with `onReceive()` before `begin()`.

The receiver's `begin()` waits until it has found a transmitter that sends its universe. An optional
callback is called meanwhile, and ends the search by returning false. `begin()` then returns false,
as it does when WiFi does not start.

**When the transmitter is gone**, the last values stay readable, and receiving goes on as soon as it
is back. After 15 s without data (`setLossTimeout()`, 0 = never), the receiver gives it up and looks
for a transmitter again, in the background: on all channels if `begin()` got channel 0, otherwise on
the configured one. The scan keeps returning to the channel the transmitter was on, so a receiver
that was only out of range, for a minute or for an hour, has values again within about 0.6 s.
`isLocked()` is false until it has found one, and `lastRxMillis()` tells when the last packet
arrived. The library never restarts the board and does not touch the task watchdog.

Examples: [`BasicReceiver`](examples/BasicReceiver/BasicReceiver.ino) (the shortest one),
[`Receiver`](examples/Receiver/Receiver.ino), [`Transmitter`](examples/Transmitter/Transmitter.ino)
(a minimal one), [`DMXNow-Transmitter`](examples/DMXNow-Transmitter/DMXNow-Transmitter.ino) (the complete one).
For DMX-controlled props built on DMXNow, see [DMXGadget](https://github.com/carstenkoester/DMXGadget).

## Installation

- **Arduino IDE**: install DMXNow from the Library Manager. Needs the ESP32 Arduino core 3.3.0 or
  later. The `DMXNow-Transmitter` example also needs BLEConfig and sACN from the Library Manager,
  and Ethernet for boards with a W5500.
- **PlatformIO**: `lib_deps = carstenkoester/DMXNow@^1.0.0`, with a platform
  that provides the Arduino ESP32 core 3.3+ (for example
  [pioarduino](https://github.com/pioarduino/platform-espressif32)).

## Protocol

The packet format and the rules for transmitters and receivers are specified in
[PROTOCOL.md](PROTOCOL.md) (CC BY 4.0: free to implement elsewhere). In short: one ESP-NOW v2
broadcast frame carries a 16-byte header (magic `DmXN`, version, priority, universe, sequence
number, type, flags, offset, length) and up to 513 bytes of DMX data (start code + 512 slots).

## PHY rate

The transmitter sends at 802.11b 11 Mbps by default (`DMXNowTransmitter::setPhyRate()` changes
it; call it before or after `begin()`). Receivers accept any rate. Measured on a busy 2.4 GHz
channel, OFDM rates (802.11g, HT) lost about 2-3% of packets and the 802.11b rates 0-0.7%.
A full-universe packet takes ~0.51 ms of air at 11 Mbps (HT20 MCS1 SGI: ~0.36 ms).

The bundled transmitter sketch (`examples/DMXNow-Transmitter/`) selects the rate with the BLEConfig item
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

## Repeating changes

ESP-NOW broadcasts are neither acknowledged nor retried. `DMXNowTransmitter::setRepeat(true)`
sends every change a second time, `DMXNOW_REPEAT_DELAY_MS` (5 ms) later: a separate transmission
with its own sequence number and `NEW` = 0, so receivers need nothing special. A receiver that
lost the first copy to a short disturbance on air still gets the change 5 ms later. If the next
change comes within those 5 ms, that one is repeated instead.

The cost is airtime: while values change, every packet goes out twice, and with constant change
(fades, moving heads, anything that changes in every sACN frame) that is all of them. Idle
keepalives are not repeated. Off by default; the transmitter sketch has the BLEConfig item
"Repeat Changes" (0/1), applied immediately.

## Packet checks

The library's receiver (`dmxnow_check_packet()` in `src/DMXNowPacket.h`) discards a packet that
is shorter than the 16-byte header, does not start with `DmXN`, has another version, a type
other than 0x00 or reserved flag bits set, has a length of 0 or longer than the bytes
received, has offset + length beyond 513 (start code + 512 slots), or, at offset 0, a start
code other than 0x00 (null start code). Packets for other universes are counted, not used.


## WiFi channel

Transmitter and receivers must use the same WiFi channel (see PROTOCOL.md). Out of the box both
use channel 1 and universe 1 (`DMXNOW_DEFAULT_WIFI_CHANNEL`, `DMXNOW_DEFAULT_UNIVERSE` in
`src/DMXNow.h`), so a transmitter and a receiver with default settings work together. A receiver can
also find the channel by itself: `begin()` with channel 0 scans channels 1-13 (300 ms each, over
and over) until it hears a transmitter sending its universe, then stays on that channel
(`wifiChannel`) until the transmitter has been gone for 15 s. A full pass takes about 4 s. The channel
found is not stored: the next boot scans again. `DMXNowTransmitter::setChannel()` moves
a running transmitter to another channel. The bundled transmitter sketch (`examples/DMXNow-Transmitter/`) keeps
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

The examples in [`examples/`](examples/) are licensed under [0BSD](examples/LICENSE): copy them
into your own sketches and change them freely, without any conditions. The exception is the complete
transmitter, [`examples/DMXNow-Transmitter/`](examples/DMXNow-Transmitter/): it is under the MPL-2.0,
like the library.

The protocol specification, [PROTOCOL.md](PROTOCOL.md), is licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
