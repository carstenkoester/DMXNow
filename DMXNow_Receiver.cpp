// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

/*
  DMXNow_Receiver.cpp - Library for receiving DMX using ESP32 ESP-Now
  Carsten Koester, carsten@ckoester.net, May-2024.
*/

#include "DMXNow_Receiver.h"
#include <esp_task_wdt.h>

#include "WiFi.h"
#include "esp_wifi.h"

/*
 * Static members
 */
unsigned char DMXNow_Receiver::wifiChannel;
uint16_t DMXNow_Receiver::dmxUniverse;

esp_task_wdt_user_handle_t DMXNow_Receiver::wdt_handle;
void (*DMXNow_Receiver::_receiveCallback)() = nullptr;
DMXNow_Receiver::ESP_NOW_Peer_Class* DMXNow_Receiver::_peer = nullptr;

unsigned int DMXNow_Receiver::_rxCount = 0;
unsigned int DMXNow_Receiver::_rxInvalid = 0;
unsigned int DMXNow_Receiver::_rxOverruns = 0;
unsigned int DMXNow_Receiver::_rxSeqErrors = 0;
unsigned int DMXNow_Receiver::_rxWrongUniverse = 0;

void DMXNow_Receiver::_register_new_peer(const esp_now_recv_info_t *info, const uint8_t *data, int len, void *arg)
{
  if (!memcmp(info->des_addr, ESP_NOW.BROADCAST_ADDR, 6) == 0) {
    // The receiver will only process broadcast messages
    Serial.printf("Ignoring unicast message from " MACSTR, MAC2STR(info->src_addr));
    return;
  }

  Serial.printf("Unknown peer " MACSTR " sent a broadcast message\n", MAC2STR(info->src_addr));
  if (_peer) {
    Serial.printf("Already have a peer. Ignoring new peer.\n");
    return;
  }
  Serial.println("Registering the peer as a transmitter");

  _peer = new ESP_NOW_Peer_Class(info->src_addr, wifiChannel, WIFI_IF_STA, NULL, (uint8_t *) arg);

  if (!_peer->add_peer()) {
    Serial.println("Failed to register the new peer");
    return;
  }
  esp_err_t r =  esp_now_set_peer_rate_config(info->src_addr, &dmxnow_rate_config);
  if (r != ESP_OK) {
    Serial.printf("Failed to set ESP-Now rate: %d\n", r);
    return;
  }
}

DMXNow_Receiver::DMXNow_Receiver()
{
}

void DMXNow_Receiver::begin(uint8_t channel, uint16_t universe, void (*receiveCallback)())
{
  uint32_t esp_now_version;
  uint8_t mac[6];

  // Callback
  _receiveCallback = receiveCallback;

  // WiFi
  wifiChannel = channel;
  WiFi.mode(WIFI_STA);
  WiFi.setChannel(wifiChannel);
  if (debug) {
    Serial.printf("Starting WiFi");
  }

  while (!WiFi.STA.started()) {
    delay(100);
    if (debug) {
      Serial.printf(".");
    }
  }
  if (debug) {
    Serial.printf("\n");
  }

  WiFi.macAddress(mac);
  Serial.printf("DMXNow Receiver\n");
  Serial.printf("Wi-Fi parameters:\n");
  Serial.printf("  Mode: STA\n");
  Serial.printf("  MAC Address: %02x:%02x:%02x:%02x:%02x:%02x\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  Serial.printf("  Channel: %d\n", wifiChannel);

  // ESP-Now
  esp_wifi_set_ps(WIFI_PS_NONE);
  if (!ESP_NOW.begin()) {
    Serial.println("Failed to initialize ESP-NOW");
    Serial.println("Reboting in 5 seconds...");
    delay(5000);
    ESP.restart();
  }

  // Print the ESP-Now version (for debugging purposes)
  esp_err_t r2 = esp_now_get_version(&esp_now_version);
  Serial.printf("ESP-Now version: %d\n", esp_now_version);

  // Register the new peer callback
  ESP_NOW.onNewPeer(_register_new_peer, &dmxBuffer);

  // Clear the DMX buffer
  dmxUniverse = universe;
  memset(&dmxBuffer, 0x00, sizeof(dmxBuffer)); // Clear DMX buffer
}