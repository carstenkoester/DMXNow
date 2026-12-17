// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

/*
  DMXNow_Transmitter.cpp - Library for transmitting DMX using ESP32 ESP-Now
  Carsten Koester, carsten@ckoester.net, Apr-2025.
*/

#include "DMXNow_Transmitter.h"
#include <esp_task_wdt.h>

#include "WiFi.h"
#include "esp_wifi.h"

/*
 * Static members
 */
unsigned char DMXNow_Transmitter::wifiChannel = 1;
// esp_task_wdt_user_handle_t DMXNow_Transmitter::wdt_handle;
void (*DMXNow_Transmitter::_transmitCallback)() = nullptr;
DMXNow_Transmitter::ESP_NOW_Broadcast_Peer_Class* DMXNow_Transmitter::_peer = nullptr;

unsigned int DMXNow_Transmitter::_txCount = 0;
unsigned int DMXNow_Transmitter::_txFail = 0;
unsigned long DMXNow_Transmitter::_txMillis;


DMXNow_Transmitter::DMXNow_Transmitter()
{
}

void DMXNow_Transmitter::begin(uint8_t channel, uint16_t universe, void (*transmitCallback)())
{
  uint8_t mac[6];

  // Callback
  _transmitCallback = transmitCallback;

  // WiFi
  wifiChannel = channel;

  // Initialize the Wi-Fi module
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
  Serial.printf("DMXNow Transmitter\n");
  Serial.printf("Wi-Fi parameters:\n");
  Serial.printf("  Mode: STA\n");
  Serial.printf("  MAC Address: %02x:%02x:%02x:%02x:%02x:%02x\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  Serial.printf("  Channel: %d\n", wifiChannel);

  // Disable WiFi modem sleep. With the Arduino default (modem sleep on), ESP-NOW frames are
  // held until the radio wakes: on the bench this delayed ~25-40% of packets by 0-32 ms and
  // spread the 250 ms keepalive interval to 216-284 ms. The receiver already does this.
  esp_wifi_set_ps(WIFI_PS_NONE);

  // Register the broadcast peer
  _peer = new ESP_NOW_Broadcast_Peer_Class(wifiChannel, WIFI_IF_STA, NULL);

  if (!_peer->begin()) {
    Serial.println("Failed to initialize broadcast peer");
    Serial.println("Rebooting in 5 seconds...");
    delay(5000);
    ESP.restart();
  }

  // Sequence numbers start over: flag the first packets RST so receivers resynchronize
  dmxnow_sequence = 0;
  _resetPacketsLeft = DMXNOW_RESET_PACKETS;

  // Initialize the static components of the DMX-Now packet
  dmxNowPacket.magic = dmxnow_magic;
  dmxNowPacket.version = 1;
  dmxNowPacket.priority = 100;
  dmxNowPacket.universe = universe;
  dmxNowPacket.type = 0;

  // In current version of code, we will always be transmitting complete buffers
  dmxNowPacket.offset = 0;
  dmxNowPacket.length = DMX_BUFSIZE_WITH_START_CODE;

  memset(&dmxNowPacket.payload, 0x00, DMX_BUFSIZE_WITH_START_CODE);

  // Pointer to the actual DMX slots
  dmxBuffer = &dmxNowPacket.payload[1];

  // Start the output task
  xTaskCreatePinnedToCore(
    _startDMXTransmitThread, /* Function to implement the task */
    "DMX Transmit Thread",   /* Name of the task */
    10000,                   /* Stack size in words */
    this,                    /* Task input parameter */
    0,                       /* Priority of the task */
    &_dmxTransmitTask,       /* Task handle. */
    0                        /* Core where the task should run */
  );
}

bool DMXNow_Transmitter::setPhyRate(wifi_phy_mode_t phymode, wifi_phy_rate_t rate)
{
  dmxnow_rate_config.phymode = phymode;
  dmxnow_rate_config.rate = rate;
  if (_peer == nullptr) {
    return true;  // applied in begin()
  }
  std::lock_guard<std::mutex> lock(_transmitLock);
  return esp_now_set_peer_rate_config(ESP_NOW.BROADCAST_ADDR, &dmxnow_rate_config) == ESP_OK;
}

bool DMXNow_Transmitter::setValue(unsigned int address, uint8_t value) {
  if (address > 512) {
    return false;
  }

  if (dmxNowPacket.payload[address] == value) {
    return false;
  }

  dmxNowPacket.payload[address] = value;
  _transmit(true);
  return true;
}

bool DMXNow_Transmitter::setValues(unsigned int startAddress, unsigned int length, void* buffer) {
  if (startAddress + length - 1 > 512) {
    return false;
  }
  if (memcmp(&dmxNowPacket.payload[startAddress], buffer, length) == 0) {
    return false;
  }

  memcpy(&dmxNowPacket.payload[startAddress], buffer, length);
  _transmit(true);
  return true;
}

void DMXNow_Transmitter::setRepeat(bool enable, uint16_t delayMs)
{
  std::lock_guard<std::mutex> lock(_transmitLock);
  _repeat = enable;
  _repeatDelayMs = delayMs;
  if (!enable) {
    _repeatPending = false;
  }
}

bool DMXNow_Transmitter::_transmit(bool changed)
{
  // (Try to) make this thread safe in case both the periodic update and the ad-hoc update occur at the same time
  std::lock_guard<std::mutex> lock(_transmitLock);
  return _send(changed);
}

void DMXNow_Transmitter::_transmitRepeatIfDue()
{
  std::lock_guard<std::mutex> lock(_transmitLock);
  if (!_repeatPending || (long)(millis() - _repeatAtMillis) < 0) {
    return;
  }
  _txRepeats++;
  _send(false);   // same payload as the change before it: NEW = 0
}

bool DMXNow_Transmitter::_send(bool changed)
{
  // A change schedules its repeat; any other transmission (the repeat itself, a keepalive)
  // carries the latest payload anyway, so nothing is left to repeat.
  _repeatPending = changed && _repeat;
  if (_repeatPending) {
    _repeatAtMillis = millis() + _repeatDelayMs;
  }

  dmxNowPacket.sequence = dmxnow_sequence++;
  dmxNowPacket.flags = dmxnow_tx_flags(changed, &_resetPacketsLeft);

  if (!_peer->send_message((uint8_t*) &dmxNowPacket, DMXNOW_HEADER_SIZE+DMX_BUFSIZE_WITH_START_CODE)) {
    _txFail++;
    return(false);
  }

  _txCount++;
  _txMillis = millis();
  
  if (_transmitCallback) {
    _transmitCallback();
  }

  return(true);
}


void DMXNow_Transmitter::_startDMXTransmitThread(void* _this)
{
  ((DMXNow_Transmitter*)_this)->_dmxTransmitLoop();
}

void DMXNow_Transmitter::_dmxTransmitLoop()
{
  // Keepalive: resend the current buffer if nothing was sent for 250 ms. Sleep one tick per
  // iteration instead of spinning: the task runs at priority 0 on core 0 and a busy loop
  // there starves IDLE0 (no idle-task watchdog feed, no light sleep, wasted power).
  while (true) {
    _transmitRepeatIfDue();
    if (millis() >= _txMillis + 250) {
      _transmit(false);
    }
    vTaskDelay(1);
  }
}

bool DMXNow_Transmitter::setChannel(uint8_t channel)
{
  if (channel < 1 || channel > 14) {
    return false;
  }
  std::lock_guard<std::mutex> lock(_transmitLock);
  if (_peer == nullptr) {
    return false;  // not started: pass the channel to begin()
  }
  if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK || !_peer->setChannel(channel)) {
    return false;
  }
  // Modifying the peer may reset its rate configuration: apply it again.
  esp_now_set_peer_rate_config(ESP_NOW.BROADCAST_ADDR, &dmxnow_rate_config);
  wifiChannel = channel;
  return true;
}
