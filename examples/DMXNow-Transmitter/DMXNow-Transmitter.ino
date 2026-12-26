// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

// A complete DMXNow transmitter: sACN (E1.31) over wired Ethernet in, DMXNow out. Needs the libraries
// BLEConfig and sACN, and for the Waveshare board also Ethernet.
//
// Supported boards (wired Ethernet for sACN input, see TransmitterEthernet.h):
//
// Waveshare ESP32-S3-ETH (W5500 on SPI). In Arduino IDE, the board should be "ESP32S3 Dev
// Module" but you should manually specify a few other board options.
// USB CDC On Boot should be "Enabled",
// Flash Size should be "16MB (128Mb)",
// PSRAM should be "OPI PSRAM",
// and Partition Scheme should be "Minimal SPIFFS (1.9MB APP with OTA)".
//
// Olimex ESP32-POE-ISO (LAN8720 on the ESP32's internal Ethernet MAC). Board "OLIMEX
// ESP32-PoE-ISO", Partition Scheme "Minimal SPIFFS (1.9MB APP with OTA)" (the sketch nearly fills
// the default scheme's app partition). Not recommended: its Ethernet clock comes from the ESP32 and is
// unstable while WiFi is used, so the Ethernet link sometimes drops (see README.md).
//
// Runtime configuration (BLEConfig library): for BLE_CONFIG_SECONDS after boot, and while a client
// stays connected, the transmitter advertises as "DMXNow-TX-xxxxxx" with these items:
//   "DMX Universe"   1-63999, default DMXNOW_DEFAULT_UNIVERSE (1): the sACN universe it listens
//                    to, and the DMXNow universe it sends. Used from the next boot.
//   "Wifi Channel"   1-13, default DMXNOW_DEFAULT_WIFI_CHANNEL (1). A receiver either uses the
//                    same channel or scans for it (receiver channel 0, see README.md).
//   "IP Address"     the Ethernet address, e.g. "2.0.0.50"; empty (default) = DHCP. Lighting
//                    networks often have no DHCP server. Used from the next boot.
//   "Netmask"        e.g. "255.0.0.0"; empty = the class default for the address (10.x.x.x and
//                    2.x.x.x: 255.0.0.0). Used with "IP Address", from the next boot.
//   "PHY Rate Index" 0-27, default 3 (802.11b 11 Mbps): index into PHY_RATES below. Receivers
//                    accept any rate. The mapping and the recommended choices are in README.md.
//   "Repeat Changes" 0/1, default 0: send each change twice, the second time DMXNOW_REPEAT_DELAY_MS
//                    later. Recovers changes lost to short disturbances on air; doubles the
//                    airtime while values change. See README.md.
//
// Until the first sACN data arrives, the transmitter sends nothing. When sACN stops, it goes on
// repeating the last values.
//
// Values are stored in flash. A change of the channel, the rate or Repeat Changes applies
// immediately; the universe, IP address and netmask are used from the next boot.

// Wired Ethernet related
#include "TransmitterEthernet.h"
#include "sACN.h"

// WiFi/ESP-Now
#include "DMXNowTransmitter.h"

// Runtime configuration over BLE
#include <BLEConfig.h>


/*
 * Definitions
 */
#define WIFI_CHANNEL_MIN                1
#define WIFI_CHANNEL_MAX                13    // 14 would need the WiFi country set to JP
#define UNIVERSE_MIN                    1     // sACN (E1.31) universes 1..63999
#define UNIVERSE_MAX                    63999
#define BLE_CONFIG_SECONDS              60
#define DEFAULT_PHY_RATE_INDEX          3     // 802.11b 11 Mbps

/*
 * Runtime
 */

DMXNowTransmitter transmitter;
BLEConfig config;
// "PHY Rate Index" values. Keep in step with the table in README.md.
struct phy_rate_t { const char* name; wifi_phy_mode_t mode; wifi_phy_rate_t rate; };
static const phy_rate_t PHY_RATES[] = {
  {"11b 1 Mbps",        WIFI_PHY_MODE_11B,  WIFI_PHY_RATE_1M_L},      //  0
  {"11b 2 Mbps",        WIFI_PHY_MODE_11B,  WIFI_PHY_RATE_2M_S},      //  1
  {"11b 5.5 Mbps",      WIFI_PHY_MODE_11B,  WIFI_PHY_RATE_5M_S},      //  2
  {"11b 11 Mbps",       WIFI_PHY_MODE_11B,  WIFI_PHY_RATE_11M_S},     //  3 (default)
  {"11g 6 Mbps",        WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_6M},        //  4
  {"11g 9 Mbps",        WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_9M},        //  5
  {"11g 12 Mbps",       WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_12M},       //  6
  {"11g 18 Mbps",       WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_18M},       //  7
  {"11g 24 Mbps",       WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_24M},       //  8
  {"11g 36 Mbps",       WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_36M},       //  9
  {"11g 48 Mbps",       WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_48M},       // 10
  {"11g 54 Mbps",       WIFI_PHY_MODE_11G,  WIFI_PHY_RATE_54M},       // 11
  {"HT20 MCS0",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS0_LGI},  // 12
  {"HT20 MCS1",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS1_LGI},  // 13
  {"HT20 MCS2",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS2_LGI},  // 14
  {"HT20 MCS3",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS3_LGI},  // 15
  {"HT20 MCS4",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS4_LGI},  // 16
  {"HT20 MCS5",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS5_LGI},  // 17
  {"HT20 MCS6",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS6_LGI},  // 18
  {"HT20 MCS7",         WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS7_LGI},  // 19
  {"HT20 MCS0 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS0_SGI},  // 20
  {"HT20 MCS1 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS1_SGI},  // 21
  {"HT20 MCS2 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS2_SGI},  // 22
  {"HT20 MCS3 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS3_SGI},  // 23
  {"HT20 MCS4 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS4_SGI},  // 24
  {"HT20 MCS5 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS5_SGI},  // 25
  {"HT20 MCS6 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS6_SGI},  // 26
  {"HT20 MCS7 SGI",     WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS7_SGI},  // 27
};
static constexpr unsigned int PHY_RATE_COUNT = sizeof(PHY_RATES) / sizeof(PHY_RATES[0]);

BLEUIntConfigItem universe("DMX Universe", DMXNOW_DEFAULT_UNIVERSE, UNIVERSE_MIN, UNIVERSE_MAX);
BLEUIntConfigItem wifiChannel("Wifi Channel", DMXNOW_DEFAULT_WIFI_CHANNEL, WIFI_CHANNEL_MIN, WIFI_CHANNEL_MAX);
BLEUIntConfigItem phyRateIndex("PHY Rate Index", DEFAULT_PHY_RATE_INDEX, 0, PHY_RATE_COUNT - 1);
unsigned int phyRateApplied = DEFAULT_PHY_RATE_INDEX;
BLEUIntConfigItem repeatChanges("Repeat Changes", 0, 0, 1);
BLEStringConfigItem ipAddress("IP Address", "", 15);
BLEStringConfigItem netmask("Netmask", "", 15);

// "IP Address" / "Netmask" -> the static address and netmask, or INADDR_NONE for DHCP.
// A netmask left empty gets the classful default (A 255.0.0.0, B 255.255.0.0, C 255.255.255.0).
void staticAddress(IPAddress& ip, IPAddress& mask)
{
  ip = INADDR_NONE;
  mask = INADDR_NONE;
  if (ipAddress.value().empty()) {
    return;
  }
  IPAddress parsed;
  if (!parsed.fromString(ipAddress.value().c_str()) || parsed == INADDR_NONE) {
    Serial.printf("IP Address \"%s\" is not an IPv4 address, using DHCP\n", ipAddress.value().c_str());
    return;
  }
  IPAddress parsedMask;
  if (netmask.value().empty()) {
    parsedMask = parsed[0] < 128 ? IPAddress(255, 0, 0, 0) : parsed[0] < 192 ? IPAddress(255, 255, 0, 0) : IPAddress(255, 255, 255, 0);
  } else if (!parsedMask.fromString(netmask.value().c_str())) {
    Serial.printf("Netmask \"%s\" is not valid, using DHCP\n", netmask.value().c_str());
    return;
  }
  ip = parsed;
  mask = parsedMask;
  Serial.printf("Static IP address %s, netmask %s\n", ip.toString().c_str(), mask.toString().c_str());
}

// Apply PHY_RATES[index]; before begin() it is stored and used by begin().
void applyPhyRate(unsigned int index)
{
  if (index >= PHY_RATE_COUNT) {
    return;
  }
  if (transmitter.setPhyRate(PHY_RATES[index].mode, PHY_RATES[index].rate)) {
    phyRateApplied = index;
    Serial.printf("PHY rate %u: %s\n", index, PHY_RATES[index].name);
  } else {
    Serial.printf("PHY rate %u (%s) refused, staying on %u\n", index, PHY_RATES[index].name, phyRateApplied);
  }
}
unsigned long SACNRxCount = 0;

Receiver recv(transmitterUdp);

bool haveSACN = false;   // the current sACN data has been passed on

void receiveSACN() {
  haveSACN = true;
  SACNRxCount++;
  transmitter.setValues(1, DMX_BUFSIZE, recv.dmx());
}

void newSource() {
  Serial.print("new source name: ");
  Serial.println(recv.name());
}

void timeOut() {
  Serial.println("Timeout!");
  haveSACN = false;   // the last values are repeated until sACN is back
}

unsigned long last_status;

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("Program start");

  config.begin("DMXNow-TX");
  config.setTimeout(BLE_CONFIG_SECONDS, [] { Serial.println("Disabling Bluetooth configuration"); });
  config.addItem(universe);
  config.addItem(wifiChannel);
  config.addItem(phyRateIndex);
  config.addItem(repeatChanges);
  config.addItem(ipAddress);
  config.addItem(netmask);
  config.advertise();
  Serial.printf("BLE name: %s (configuration for %d s after boot)\n", config.getName().c_str(), BLE_CONFIG_SECONDS);

  applyPhyRate(phyRateIndex.value());
  transmitter.setRepeat(repeatChanges.value() != 0);
  Serial.printf("Universe %u (sACN in, DMXNow out)\n", universe.value());
  if (!transmitter.begin(wifiChannel.value(), universe.value())) {
    Serial.println("Restarting in 5 seconds...");
    delay(5000);
    ESP.restart();
  }

  IPAddress ip, mask;
  staticAddress(ip, mask);
  ethernetBegin(ip, mask);

  recv.callbackDMX(receiveSACN);
  recv.callbackSource(newSource);
  recv.callbackTimeout(timeOut);
  recv.begin(universe.value());
  Serial.println("sACN start");

  last_status = millis();
}


void loop() {
  // The sACN library calls receiveSACN() when a value changes, compared with all zeros at the start
  // and after a timeout. A source that starts with everything at zero has to be passed on too: the
  // transmitter is silent until it gets its first values, and repeats old ones after a timeout.
  if (recv.update() && !haveSACN) {
    receiveSACN();
  }

  config.loop();   // closes the configuration window after BLE_CONFIG_SECONDS
  static unsigned int channelTried = 0;  // don't retry a refused value every loop
  if (wifiChannel.value() != transmitter.wifiChannel && wifiChannel.value() != channelTried) {
    channelTried = wifiChannel.value();
    if (transmitter.setChannel(wifiChannel.value())) {
      Serial.printf("WiFi channel changed to %u\n", transmitter.wifiChannel);
    } else {
      Serial.printf("WiFi channel %u refused, staying on %u\n", wifiChannel.value(), transmitter.wifiChannel);
    }
  }

  static unsigned int rateTried = DEFAULT_PHY_RATE_INDEX;
  if (phyRateIndex.value() != phyRateApplied && phyRateIndex.value() != rateTried) {
    rateTried = phyRateIndex.value();
    applyPhyRate(phyRateIndex.value());
  }

  if ((repeatChanges.value() != 0) != transmitter.repeat()) {
    transmitter.setRepeat(repeatChanges.value() != 0);
    Serial.printf("Repeat changes %s\n", transmitter.repeat() ? "on" : "off");
  }

  if (millis() > last_status+1000) {
    unsigned int attempts = transmitter.txCount() + transmitter.txFail();
    float failPercent = attempts > 0 ? 100.0f * transmitter.txFail() / attempts : 0.0f;
    Serial.printf("SACN Rx %d Sent %d fail %d (%0.03f%%) ch %u rate %u repeat %d rep %u\n", SACNRxCount, transmitter.txCount(), transmitter.txFail(), failPercent, transmitter.wifiChannel, phyRateApplied, transmitter.repeat() ? 1 : 0, transmitter.txRepeats());
    last_status = millis();
  }
}