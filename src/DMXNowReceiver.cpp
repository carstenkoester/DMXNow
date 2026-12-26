// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

/*
  DMXNowReceiver.cpp - Library for receiving DMX using ESP32 ESP-Now
  Carsten Koester, carsten@ckoester.net, May-2024.
*/

#include "DMXNowReceiver.h"

#include <esp_event.h>
#include <esp_wifi.h>

static const uint8_t BROADCAST_ADDR[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

/*
 * Static members
 */
unsigned char DMXNowReceiver::wifiChannel;
uint16_t DMXNowReceiver::dmxUniverse;

std::function<void(bool changed)> DMXNowReceiver::_receiveCallback = nullptr;
std::atomic<bool> DMXNowReceiver::_newValues{false};
uint8_t* DMXNowReceiver::_dmxBuffer = nullptr;
portMUX_TYPE DMXNowReceiver::_bufferLock = portMUX_INITIALIZER_UNLOCKED;
uint8_t DMXNowReceiver::_xmtr[6];
volatile bool DMXNowReceiver::_haveXmtr = false;
volatile int DMXNowReceiver::_rssi = 0;
uint16_t DMXNowReceiver::_expectedSequence = 0;
volatile unsigned int DMXNowReceiver::_rxSinceLock = 0;
volatile unsigned long DMXNowReceiver::_lastRxMillis = 0;
volatile unsigned long DMXNowReceiver::_lossTimeout = DMXNOW_LOSS_TIMEOUT_MS;
bool DMXNowReceiver::_autoChannel = false;
volatile bool DMXNowReceiver::_scanning = false;
uint8_t DMXNowReceiver::_scanChannel = 0;
uint8_t DMXNowReceiver::_homeChannel = 0;
uint8_t DMXNowReceiver::_radioChannel = 0;
esp_timer_handle_t DMXNowReceiver::_searchTimer = nullptr;
portMUX_TYPE DMXNowReceiver::_searchLock = portMUX_INITIALIZER_UNLOCKED;

unsigned int DMXNowReceiver::_rxCount = 0;
unsigned int DMXNowReceiver::_rxInvalid = 0;
unsigned int DMXNowReceiver::_rxSeqErrors = 0;
unsigned int DMXNowReceiver::_rxWrongUniverse = 0;

void DMXNowReceiver::getValues(unsigned int startAddress, unsigned int length, void* buffer) const
{
  portENTER_CRITICAL(&_bufferLock);
  dmxnow_get_slots(dmxBuffer, startAddress, length, buffer);
  portEXIT_CRITICAL(&_bufferLock);
}

// ESP-NOW receive callback (WiFi task). The receiver only processes broadcasts, and once it has
// locked to a transmitter only those from that one.
void DMXNowReceiver::_onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
  if (memcmp(info->des_addr, BROADCAST_ADDR, 6) != 0) {
    return;
  }
  if (!_haveXmtr && !_lockTransmitter(info, data, len)) {
    return;
  }
  if (memcmp(info->src_addr, _xmtr, 6) != 0) {
    return;
  }
  _rssi = info->rx_ctrl->rssi;

  // Header, length, range and start code checks live in DMXNowPacket.h (unit tested).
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
  bool changed = dmxnow_apply_packet(_dmxBuffer, data, &hdr);
  portEXIT_CRITICAL(&_bufferLock);

  // Housekeeping: Invoke callback function, increment statistics
  _lastRxMillis = millis();
  if (changed) {
    _newValues = true;
  }
  if (_receiveCallback) {
    _receiveCallback(changed);
  }
  _rxCount++;
  _rxSinceLock = _rxSinceLock + 1;
  _expectedSequence = hdr.sequence + 1;
}

// Lock to the first DMXNow transmitter that sends this universe. Other ESP-NOW broadcasts and
// transmitters for other universes are ignored. Returns true if this packet is from a transmitter for us.
bool DMXNowReceiver::_lockTransmitter(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
  dmxnow_header_t hdr;
  dmxnow_check_t check = dmxnow_check_packet(data, len, dmxUniverse, &hdr);
  if (check == dmxnow_check_t::WRONG_UNIVERSE) {
    if (_rxWrongUniverse++ == 0) {
      Serial.printf("Heard a transmitter for universe %u, waiting for universe %u\n", hdr.universe, dmxUniverse);
    }
    return false;
  }
  if (check != dmxnow_check_t::OK) {
    return false;
  }

  if (_scanning) {
    // Stop on the channel the packet came in on. If the search timer has moved the radio on since,
    // it moves it back. (Only the timer sets the channel: setting it here, in the WiFi task, while
    // the timer waits for that same task to do so could block both.)
    portENTER_CRITICAL(&_searchLock);
    _scanning = false;
    wifiChannel = info->rx_ctrl->channel;
    portEXIT_CRITICAL(&_searchLock);
    Serial.printf("Scan: found a transmitter for universe %u on channel %u\n", dmxUniverse, wifiChannel);
  }

  Serial.printf("Locking to transmitter " MACSTR "\n", MAC2STR(info->src_addr));
  memcpy(_xmtr, info->src_addr, 6);
  _rssi = info->rx_ctrl->rssi;
  _homeChannel = wifiChannel;
  _expectedSequence = hdr.sequence;
  _rxSinceLock = 0;
  _lastRxMillis = millis();
  _haveXmtr = true;
  return true;
}

DMXNowReceiver::DMXNowReceiver()
{
}

// Search timer (esp_timer task), every DMXNOW_SCAN_DWELL_MS: notice that the transmitter is gone,
// and while scanning move on to the next channel. After a signal loss, every other step goes back to the
// channel the transmitter was on: most likely it is still there, and the receiver was out of range.
void DMXNowReceiver::_searchTick(void *arg)
{
  if (_haveXmtr && _lossTimeout > 0) {
    // Read the time of the last packet first: one that arrives in between would otherwise be
    // newer than "now", and the difference would wrap to a huge number.
    unsigned long lastRx = _lastRxMillis;
    if (millis() - lastRx > _lossTimeout) {
      Serial.printf("Nothing received for %lu ms, searching for a transmitter\n", (unsigned long) _lossTimeout);
      _scanning = _autoChannel;   // before _haveXmtr: the receive callback looks at that one first
      _haveXmtr = false;
    }
  }

  portENTER_CRITICAL(&_searchLock);
  if (_scanning) {
    if (_homeChannel != 0 && wifiChannel != _homeChannel) {
      wifiChannel = _homeChannel;
    } else {
      do {
        _scanChannel = (_scanChannel >= DMXNOW_SCAN_CHANNEL_MAX) ? DMXNOW_SCAN_CHANNEL_MIN : _scanChannel + 1;
      } while (_scanChannel == _homeChannel);
      wifiChannel = _scanChannel;
    }
  }
  portEXIT_CRITICAL(&_searchLock);

  // The second time around: the receive callback has found the transmitter meanwhile, on the
  // channel we just left.
  for (int i = 0; i < 2 && _radioChannel != wifiChannel; i++) {
    uint8_t channel = wifiChannel;
    if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) == ESP_OK) {
      _radioChannel = channel;
    }
  }
}

bool DMXNowReceiver::begin(uint8_t channel, uint16_t universe, std::function<bool()> searchCallback)
{
  if (_searchTimer != nullptr) {
    _stop();   // begin() was called before
  }

  // Clear the DMX buffer
  _dmxBuffer = dmxBuffer;
  memset(dmxBuffer, 0x00, sizeof(dmxBuffer));

  // Channel 0: scan, starting on the first channel.
  _autoChannel = (channel == 0);
  _scanning = _autoChannel;
  wifiChannel = _autoChannel ? DMXNOW_SCAN_CHANNEL_MIN : channel;
  dmxUniverse = universe;
  _scanChannel = wifiChannel;
  _homeChannel = 0;
  _haveXmtr = false;

  if (!_start()) {
    _stop();
    return(false);
  }

  while (!isLocked()) {
    if (searchCallback && !searchCallback()) {
      _stop();
      return(false);
    }
    delay(10);
  }
  _newValues = true;   // the first values are new to the sketch, whatever they are
  return(true);
}

// Start the radio on wifiChannel, and the search timer.
bool DMXNowReceiver::_start()
{
  uint32_t esp_now_version;
  uint8_t mac[6];

  auto ok = [](const char* what, esp_err_t err) {
    if (err != ESP_OK) {
      Serial.printf("%s failed: %s\n", what, esp_err_to_name(err));
    }
    return err == ESP_OK;
  };

  // The WiFi driver as Arduino's WiFi.mode(WIFI_STA) starts it (same buffers), without network
  // interfaces. The default event loop may exist already.
  esp_err_t err = esp_event_loop_create_default();
  if (err != ESP_ERR_INVALID_STATE && !ok("esp_event_loop_create_default", err)) return(false);
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.static_tx_buf_num = 0;
  cfg.dynamic_tx_buf_num = 32;
  cfg.tx_buf_type = 1;
  cfg.cache_tx_buf_num = 4;
  cfg.static_rx_buf_num = 4;
  cfg.dynamic_rx_buf_num = 32;
  if (!ok("esp_wifi_init", esp_wifi_init(&cfg))) return(false);
  if (!ok("esp_wifi_set_storage", esp_wifi_set_storage(WIFI_STORAGE_RAM))) return(false);
  if (!ok("esp_wifi_set_mode", esp_wifi_set_mode(WIFI_MODE_STA))) return(false);
  if (!ok("esp_wifi_start", esp_wifi_start())) return(false);
  if (!ok("esp_wifi_set_channel", esp_wifi_set_channel(wifiChannel, WIFI_SECOND_CHAN_NONE))) return(false);
  _radioChannel = wifiChannel;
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
  if (!ok("esp_now_init", esp_now_init())) return(false);
  esp_now_get_version(&esp_now_version);
  Serial.printf("ESP-Now version: %lu\n", (unsigned long) esp_now_version);

  // The timer first: it corrects the channel after the receive callback has found a transmitter.
  const esp_timer_create_args_t args = { .callback = _searchTick, .name = "dmxnow_search" };
  if (_searchTimer == nullptr && !ok("esp_timer_create", esp_timer_create(&args, &_searchTimer))) return(false);
  if (!ok("esp_timer_start_periodic", esp_timer_start_periodic(_searchTimer, DMXNOW_SCAN_DWELL_MS * 1000ULL))) return(false);
  return(ok("esp_now_register_recv_cb", esp_now_register_recv_cb(_onReceive)));
}

// Undo _start(), however far it got: errors from parts that are not running don't matter.
void DMXNowReceiver::_stop()
{
  if (_searchTimer != nullptr) {
    esp_timer_stop(_searchTimer);
  }
  esp_now_deinit();
  esp_wifi_stop();
  esp_wifi_deinit();
  _haveXmtr = false;
  _scanning = false;
}
