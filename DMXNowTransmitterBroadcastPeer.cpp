// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#include "DMXNowTransmitter.h"

#include "WiFi.h"
#include "esp_wifi.h"

DMXNowTransmitter::BroadcastPeer::BroadcastPeer(uint8_t channel, wifi_interface_t iface, const uint8_t *lmk) : 
  ESP_NOW_Peer(ESP_NOW.BROADCAST_ADDR, channel, iface, lmk)
{
}

DMXNowTransmitter::BroadcastPeer::~BroadcastPeer()
{
  remove();
}

bool DMXNowTransmitter::BroadcastPeer::begin()
{
  esp_err_t esp_err;
  uint32_t espnow_version;

  esp_wifi_set_ps(WIFI_PS_NONE);
  if (!ESP_NOW.begin() || !add()) {
    Serial.printf("Failed to initialize ESP-NOW or register the broadcast peer\n");
    return(false);
  }

  esp_err =  esp_now_set_peer_rate_config(ESP_NOW.BROADCAST_ADDR, &dmxnow_rate_config);
  if (esp_err != ESP_OK) {
    Serial.printf("Failed to set ESP-Now rate\n");
    return(false);
  }

  esp_now_get_version(&espnow_version);
  Serial.printf("ESP-Now version %d\n", espnow_version);
    
  return true;
}

bool DMXNowTransmitter::BroadcastPeer::sendMessage(const uint8_t* data, size_t len) {
  return (send(data, len));
}