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

#include <esp_event.h>
#include <esp_wifi.h>

static const uint8_t BROADCAST_ADDR[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

/*
 * Static members
 */
unsigned char DMXNow_Receiver::wifiChannel;
uint16_t DMXNow_Receiver::dmxUniverse;

esp_task_wdt_user_handle_t DMXNow_Receiver::wdt_handle;
void (*DMXNow_Receiver::_receiveCallback)() = nullptr;
uint8_t* DMXNow_Receiver::_dmxBuffer = nullptr;
portMUX_TYPE DMXNow_Receiver::_bufferLock = portMUX_INITIALIZER_UNLOCKED;
uint8_t DMXNow_Receiver::_xmtr[6];
volatile bool DMXNow_Receiver::_haveXmtr = false;
volatile int DMXNow_Receiver::_rssi = 0;
uint16_t DMXNow_Receiver::_expectedSequence = 0;
volatile bool DMXNow_Receiver::_scanning = false;
esp_timer_handle_t DMXNow_Receiver::_scanTimer = nullptr;
SemaphoreHandle_t DMXNow_Receiver::_scanLock = nullptr;

unsigned int DMXNow_Receiver::_rxCount = 0;
unsigned int DMXNow_Receiver::_rxInvalid = 0;
unsigned int DMXNow_Receiver::_rxOverruns = 0;
unsigned int DMXNow_Receiver::_rxSeqErrors = 0;
unsigned int DMXNow_Receiver::_rxWrongUniverse = 0;

void DMXNow_Receiver::getValues(unsigned int startAddress, unsigned int length, void* buffer) const
{
  portENTER_CRITICAL(&_bufferLock);
  dmxnow_get_slots(dmxBuffer, startAddress, length, buffer);
  portEXIT_CRITICAL(&_bufferLock);
}

// ESP-NOW receive callback (WiFi task). The receiver only processes broadcasts, and once it has
// locked to a transmitter only those from that one.
void DMXNow_Receiver::_onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
  if (memcmp(info->des_addr, BROADCAST_ADDR, 6) != 0) {
    return;
  }
  if (!_haveXmtr) {
    _lockTransmitter(info, data, len);
    return;
  }
  if (memcmp(info->src_addr, _xmtr, 6) != 0) {
    return;
  }
  _rssi = info->rx_ctrl->rssi;

  // Header, length, range and start code checks live in DMXNow_Packet.h (unit tested).
  dmxnow_header_t hdr;
  dmxnow_check_t check = dmxnow_check_packet(data, len, dmxUniverse, &hdr);
  if (check == dmxnow_check_t::WRONG_UNIVERSE) {
    // Packet received on a different universe
    _rxWrongUniverse++;
    return;
  }
  if (check != dmxnow_check_t::OK) {
    // Not DMXNow, malformed, or not level data: ignore
    _rxInvalid++;
    return;
  }

  if (dmxnow_sequence_gap(&hdr, _expectedSequence)) {
    _rxSeqErrors++;
    if (hdr.sequence < _expectedSequence) {
      Serial.printf("exp %d got %d delta %d\n",  _expectedSequence, hdr.sequence, hdr.sequence - _expectedSequence);
    }
  }

  portENTER_CRITICAL(&_bufferLock);
  dmxnow_apply_packet(_dmxBuffer, data, &hdr);
  portEXIT_CRITICAL(&_bufferLock);

  // Housekeeping: Invoke callback function, reset WDT, increment statistics
  if (_receiveCallback) {
    _receiveCallback();
  }
  esp_task_wdt_reset_user(wdt_handle);
  _rxCount++;
  _expectedSequence = hdr.sequence + 1;
}

// Lock to the first DMXNow transmitter that sends this universe. Other ESP-NOW broadcasts and
// transmitters for other universes are ignored.
void DMXNow_Receiver::_lockTransmitter(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
  dmxnow_header_t hdr;
  dmxnow_check_t check = dmxnow_check_packet(data, len, dmxUniverse, &hdr);
  if (check == dmxnow_check_t::WRONG_UNIVERSE) {
    if (_rxWrongUniverse++ == 0) {
      Serial.printf("Heard a transmitter for universe %u, waiting for universe %u\n", hdr.universe, dmxUniverse);
    }
    return;
  }
  if (check != dmxnow_check_t::OK) {
    return;
  }

  if (_scanning) {
    // Stop on the channel the packet came in on (the scan timer may have moved on since).
    xSemaphoreTake(_scanLock, portMAX_DELAY);
    _scanning = false;
    esp_timer_stop(_scanTimer);
    wifiChannel = info->rx_ctrl->channel;
    esp_wifi_set_channel(wifiChannel, WIFI_SECOND_CHAN_NONE);
    xSemaphoreGive(_scanLock);
    Serial.printf("Scan: found a transmitter for universe %u on channel %u\n", dmxUniverse, wifiChannel);
  }

  Serial.printf("Locking to transmitter " MACSTR "\n", MAC2STR(info->src_addr));
  memcpy(_xmtr, info->src_addr, 6);
  _rssi = info->rx_ctrl->rssi;
  _haveXmtr = true;
  esp_task_wdt_add_user("DMXNow_Broadcast_Receiver", &wdt_handle);
}

void DMXNow_Receiver::_fail(const char* what, esp_err_t err)
{
  Serial.printf("%s failed: %s\n", what, esp_err_to_name(err));
  Serial.println("Rebooting in 5 seconds...");
  delay(5000);
  ESP.restart();
}

DMXNow_Receiver::DMXNow_Receiver()
{
}

// Scan timer (esp_timer task): move on to the next channel until a transmitter is found.
void DMXNow_Receiver::_scanNextChannel(void *arg)
{
  xSemaphoreTake(_scanLock, portMAX_DELAY);
  if (_scanning) {
    wifiChannel = (wifiChannel >= DMXNOW_SCAN_CHANNEL_MAX) ? DMXNOW_SCAN_CHANNEL_MIN : wifiChannel + 1;
    esp_wifi_set_channel(wifiChannel, WIFI_SECOND_CHAN_NONE);
  }
  xSemaphoreGive(_scanLock);
}

void DMXNow_Receiver::begin(uint8_t channel, uint16_t universe, void (*receiveCallback)())
{
  uint32_t esp_now_version;
  uint8_t mac[6];

  // Callback
  _receiveCallback = receiveCallback;

  // Clear the DMX buffer
  _dmxBuffer = dmxBuffer;
  memset(dmxBuffer, 0x00, sizeof(dmxBuffer));

  // WiFi. Channel 0: scan, starting on the first channel.
  if (_scanLock == nullptr) {
    _scanLock = xSemaphoreCreateMutex();
  }
  _scanning = (channel == 0);
  wifiChannel = _scanning ? DMXNOW_SCAN_CHANNEL_MIN : channel;
  dmxUniverse = universe;

  // The WiFi driver as Arduino's WiFi.mode(WIFI_STA) starts it (same buffers), without network
  // interfaces. The default event loop may exist already.
  esp_err_t err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
    _fail("esp_event_loop_create_default", err);
  }
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.static_tx_buf_num = 0;
  cfg.dynamic_tx_buf_num = 32;
  cfg.tx_buf_type = 1;
  cfg.cache_tx_buf_num = 4;
  cfg.static_rx_buf_num = 4;
  cfg.dynamic_rx_buf_num = 32;
  if ((err = esp_wifi_init(&cfg)) != ESP_OK) _fail("esp_wifi_init", err);
  if ((err = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK) _fail("esp_wifi_set_storage", err);
  if ((err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK) _fail("esp_wifi_set_mode", err);
  if ((err = esp_wifi_start()) != ESP_OK) _fail("esp_wifi_start", err);
  if ((err = esp_wifi_set_channel(wifiChannel, WIFI_SECOND_CHAN_NONE)) != ESP_OK) _fail("esp_wifi_set_channel", err);
  esp_wifi_set_ps(WIFI_PS_NONE);

  esp_wifi_get_mac(WIFI_IF_STA, mac);
  Serial.printf("DMXNow Receiver\n");
  Serial.printf("Wi-Fi parameters:\n");
  Serial.printf("  Mode: STA\n");
  Serial.printf("  MAC Address: %02x:%02x:%02x:%02x:%02x:%02x\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  if (_scanning) {
    Serial.printf("  Channel: scanning %d-%d\n", DMXNOW_SCAN_CHANNEL_MIN, DMXNOW_SCAN_CHANNEL_MAX);
  } else {
    Serial.printf("  Channel: %d\n", wifiChannel);
  }

  // ESP-Now
  if ((err = esp_now_init()) != ESP_OK) _fail("esp_now_init", err);
  esp_now_get_version(&esp_now_version);
  Serial.printf("ESP-Now version: %d\n", esp_now_version);
  if ((err = esp_now_register_recv_cb(_onReceive)) != ESP_OK) _fail("esp_now_register_recv_cb", err);

  if (_scanning) {
    const esp_timer_create_args_t args = { .callback = _scanNextChannel, .name = "dmxnow_scan" };
    if (_scanTimer == nullptr && esp_timer_create(&args, &_scanTimer) != ESP_OK) {
      Serial.println("Failed to create the channel scan timer");
      return;
    }
    esp_timer_start_periodic(_scanTimer, DMXNOW_SCAN_DWELL_MS * 1000ULL);
  }
}