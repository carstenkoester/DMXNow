// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#include "DMXNow_Transmitter.h"

#include "WiFi.h"
#include "esp_wifi.h"

DMXNow_Transmitter::ESP_NOW_Broadcast_Peer_Class::ESP_NOW_Broadcast_Peer_Class(uint8_t channel, wifi_interface_t iface, const uint8_t *lmk) : 
  ESP_NOW_Peer(ESP_NOW.BROADCAST_ADDR, channel, iface, lmk)
{
}

DMXNow_Transmitter::ESP_NOW_Broadcast_Peer_Class::~ESP_NOW_Broadcast_Peer_Class()
{
  remove();
}

bool DMXNow_Transmitter::ESP_NOW_Broadcast_Peer_Class::begin()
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

bool DMXNow_Transmitter::ESP_NOW_Broadcast_Peer_Class::send_message(const uint8_t* data, size_t len) {
  return (send(data, len));
}