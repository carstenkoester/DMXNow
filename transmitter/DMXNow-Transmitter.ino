// If you are using Arduino IDE, the board should be "ESP32S3 Dev Module"
// but you should manually specify a few other board options.
// USB CDC On Boot should be "Enabled",
// Flash Size should be "16MB (128Mb)",
// partition scheme should be "Huge APP (3MB No OTA/1MB SPIFFS)", 
// and PSRAM should be "OPI PSRAM".
//
// Runtime configuration (BLEConfig library): for BLE_CONFIG_SECONDS after boot, and while a client
// stays connected, the transmitter advertises as "DMXNow-TX-xxxxxx" with two items:
//   "Wifi Channel"   1-13, default ESPNOW_WIFI_CHANNEL. Receivers have their own "Wifi Channel"
//                    item and must be set to the same channel.
//   "PHY Rate Index" 0-27, default 3 (802.11b 11 Mbps): index into PHY_RATES below. Receivers
//                    accept any rate. The mapping and the recommended choices are in README.md.
// Values are stored in flash and used at the next boot; a change while running applies
// immediately.

// Wired Ethernet related
#include "SPI.h"
#include "Ethernet.h"
#include "sACN.h"

// WiFi/ESP-Now
#include "DMXNow_Transmitter.h"

// Runtime configuration over BLE
#include <BLEConfig.h>

// Status LED
#include <Adafruit_NeoPixel.h>          // For status LED only


/*
 * Definitions
 */
#define ETH_MISO_PIN                    12
#define ETH_MOSI_PIN                    11
#define ETH_SCLK_PIN                    13
#define ETH_CS_PIN                      14
#define ETH_INT_PIN                     10
#define ETH_RST_PIN                     9
#define ETH_ADDR                        1

#define ESPNOW_WIFI_CHANNEL             11    // Default; configurable over BLE (see top)
#define WIFI_CHANNEL_MIN                1
#define WIFI_CHANNEL_MAX                13    // 14 would need the WiFi country set to JP
#define BLE_CONFIG_SECONDS              60
#define DEFAULT_PHY_RATE_INDEX          3     // 802.11b 11 Mbps
#define NEOPIXEL_STATUS_LED_PIN         21

#define UNIVERSE                        15

/*
 * Runtime
 */

// Adafruit_NeoPixel status_led = Adafruit_NeoPixel(1, NEOPIXEL_STATUS_LED_PIN, NEO_GRB + NEO_KHZ800);
uint8_t mac[6];

DMXNow_Transmitter transmitter;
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

BLEUIntConfigItem wifiChannel("Wifi Channel", ESPNOW_WIFI_CHANNEL, WIFI_CHANNEL_MIN, WIFI_CHANNEL_MAX);
BLEUIntConfigItem phyRateIndex("PHY Rate Index", DEFAULT_PHY_RATE_INDEX, 0, PHY_RATE_COUNT - 1);
unsigned int phyRateApplied = DEFAULT_PHY_RATE_INDEX;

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

EthernetUDP sacn;
Receiver recv(sacn);

void receiveSACN() {
  SACNRxCount++;
  transmitter.setValues(1, DMX_BUFSIZE, recv.dmx());
}

void newSource() {
  Serial.print("new soure name: ");
  Serial.println(recv.name());
}

void framerate() {
  Serial.print("Framerate fps: ");
  Serial.println(recv.framerate());
}

void timeOut() {
  Serial.println("Timeout!");
}

unsigned long last_status;

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("Program start");

  SPI.begin(ETH_SCLK_PIN, ETH_MISO_PIN, ETH_MOSI_PIN, ETH_CS_PIN);
  Ethernet.init(ETH_CS_PIN);

  config.begin("DMXNow-TX");
  config.addItem(wifiChannel);
  config.addItem(phyRateIndex);
  config.advertise();
  Serial.printf("BLE name: %s (configuration for %d s after boot)\n", config.getName().c_str(), BLE_CONFIG_SECONDS);

  applyPhyRate(phyRateIndex.value());
  transmitter.begin(wifiChannel.value(), UNIVERSE);

  // Get the MAC address of the Ethernet interface
  esp_read_mac(mac, ESP_MAC_ETH);
  Serial.printf("Ethernet MAC: %02x:%02x:%02x:%02x:%02x:%02x\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

  Ethernet.begin(mac);

  // Check for Ethernet hardware present
  if (Ethernet.hardwareStatus() == EthernetNoHardware) {
    Serial.println("Ethernet shield was not found. Sorry, can't run without hardware. :(");
    while (true) {
      delay(1); // do nothing, no point running without Ethernet hardware
    }
  } else if (Ethernet.hardwareStatus() == EthernetW5100) {
    Serial.println("W5100 Ethernet controller detected.");
  } else if (Ethernet.hardwareStatus() == EthernetW5200) {
    Serial.println("W5200 Ethernet controller detected.");
  } else if (Ethernet.hardwareStatus() == EthernetW5500) {
    Serial.println("W5500 Ethernet controller detected.");
  }

  if (Ethernet.linkStatus() == LinkOFF) {
    Serial.println("Ethernet cable is not connected.");
  }
 
  Serial.print("My IP address: ");
  Serial.println(Ethernet.localIP());

  recv.callbackDMX(receiveSACN);
  recv.callbackSource(newSource);
//  recv.callbackFramerate(framerate);
  recv.callbackTimeout(timeOut);
  recv.begin(UNIVERSE);
  Serial.println("sACN start");

  last_status = millis();
}


void loop() {
  recv.update();

  config.loop();
  if (config.active() && !config.connected() && millis() > BLE_CONFIG_SECONDS * 1000UL) {
    Serial.println("Disabling Bluetooth configuration");
    config.end();
  }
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

  if (millis() > last_status+1000) {
    Serial.printf("SACN Rx %d Sent %d fail %d (%0.03f%%) ch %u rate %u\n", SACNRxCount, transmitter.txCount(), transmitter.txFail(), float(transmitter.txFail())/float(transmitter.txCount()), transmitter.wifiChannel, phyRateApplied);
    last_status = millis();
  }
}