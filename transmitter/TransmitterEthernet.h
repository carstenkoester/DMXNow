// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

/*
  TransmitterEthernet.h - wired Ethernet bring-up for the DMXNow transmitter sketch.

  Self-contained: ethernetBegin() brings up the board's Ethernet interface and returns the UDP
  object the sACN receiver listens on. With an address (not 0.0.0.0) it uses that address and
  netmask, without a gateway (sACN is multicast on the local network); otherwise it asks DHCP.
  Two kinds of hardware:

  - W5500 on SPI (Arduino "Ethernet" library), e.g. Waveshare ESP32-S3-ETH. Default.
  - The ESP32's internal Ethernet MAC with an RMII PHY (core "ETH" driver), e.g. Olimex
    ESP32-POE-ISO (LAN8720). Used automatically when building for that board
    (ARDUINO_ESP32_POE_ISO), or for any board whose variant defines ETH_PHY_TYPE when
    TRANSMITTER_ETH_INTERNAL is defined. PHY address, MDC/MDIO, power and clock pins come
    from the board variant (pins_arduino.h).
*/
#ifndef TransmitterEthernet_h
#define TransmitterEthernet_h

#include <Arduino.h>
#include <Udp.h>

#if defined(ARDUINO_ESP32_POE_ISO) && !defined(TRANSMITTER_ETH_INTERNAL)
#define TRANSMITTER_ETH_INTERNAL
#endif

#if defined(TRANSMITTER_ETH_INTERNAL)

#include <ETH.h>
#include <NetworkUdp.h>

#define TRANSMITTER_ETH_DHCP_WAIT_MS  60000   // like Ethernet.begin(mac) on the W5500

static NetworkUDP transmitterUdp;

static UDP& ethernetBegin(IPAddress ip, IPAddress netmask)
{
  if (!ETH.begin()) {
    Serial.println("Ethernet (internal MAC + PHY) failed to start. Can't run without it.");
    while (true) {
      delay(1);
    }
  }
  Serial.printf("Ethernet MAC: %s\n", ETH.macAddress().c_str());
  if (ip != INADDR_NONE) {
    if (!ETH.config(ip, INADDR_NONE, netmask)) {
      Serial.println("Static IP address refused, using DHCP");
    }
  }
  unsigned long start = millis();
  while (!ETH.hasIP() && millis() - start < TRANSMITTER_ETH_DHCP_WAIT_MS) {
    delay(100);
  }
  if (!ETH.linkUp()) {
    Serial.println("Ethernet cable is not connected.");
  }
  Serial.print("My IP address: ");
  Serial.println(ETH.localIP());
  return transmitterUdp;
}

#else  // W5500 on SPI

#include <SPI.h>
#include <Ethernet.h>
#include <esp_mac.h>

// Waveshare ESP32-S3-ETH
#ifndef ETH_MISO_PIN
#define ETH_MISO_PIN                    12
#define ETH_MOSI_PIN                    11
#define ETH_SCLK_PIN                    13
#define ETH_CS_PIN                      14
#define ETH_INT_PIN                     10
#define ETH_RST_PIN                     9
#endif

static EthernetUDP transmitterUdp;

static UDP& ethernetBegin(IPAddress ip, IPAddress netmask)
{
  SPI.begin(ETH_SCLK_PIN, ETH_MISO_PIN, ETH_MOSI_PIN, ETH_CS_PIN);
  Ethernet.init(ETH_CS_PIN);

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_ETH);
  Serial.printf("Ethernet MAC: %02x:%02x:%02x:%02x:%02x:%02x\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

  if (ip != INADDR_NONE) {
    Ethernet.begin(mac, ip, INADDR_NONE, INADDR_NONE, netmask);   // no DNS server, no gateway
  } else {
    Ethernet.begin(mac);   // DHCP, waits up to 60 s
  }

  if (Ethernet.hardwareStatus() == EthernetNoHardware) {
    Serial.println("Ethernet shield was not found. Sorry, can't run without hardware. :(");
    while (true) {
      delay(1);  // do nothing, no point running without Ethernet hardware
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
  return transmitterUdp;
}

#endif

#endif
