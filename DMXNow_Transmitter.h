// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#ifndef DMXNow_Transmitter_h
#define DMXNow_Transmitter_h

#include <mutex>

#include "Arduino.h"
#include "DMXNow.h"
#include "DMXNow_Slots.h"
#include "ESP32_NOW.h"

#include <esp_task_wdt.h>

#define DMX_BUFSIZE                   512   // Total number of slots in a DMX universe, exluding start code
#define DMX_BUFSIZE_WITH_START_CODE   513   // DMX start code plus total number of slots in a DMX universe
#define DMXNOW_REPEAT_DELAY_MS          5   // Default delay of the repeat of a change (setRepeat)

class DMXNow_Transmitter
{
  class ESP_NOW_Broadcast_Peer_Class : public ESP_NOW_Peer {
    public:
      ESP_NOW_Broadcast_Peer_Class(uint8_t channel, wifi_interface_t iface, const uint8_t *lmk);
      ~ESP_NOW_Broadcast_Peer_Class();

      bool begin();
      bool send_message(const uint8_t* data, size_t len);
  };
  
  public:
    DMXNow_Transmitter();

    void begin(uint8_t channel, uint16_t universe, void (*transmitCallback)() = nullptr);

    // Move to another WiFi channel (1-14) after begin(), e.g. after a configuration change.
    // Receivers must be on the same channel. Returns false before begin(), for an invalid
    // channel, or if the WiFi driver refuses it.
    bool setChannel(uint8_t channel);

    // DMX addresses are 1..512, as on the receiver (DMXNow_Slots.h). Reads outside that range
    // give 0; writes that reach outside it change nothing and return false.
    uint8_t getValue(unsigned int address) const { return dmxnow_get_slot(dmxBuffer, address); };
    void getValues(unsigned int startAddress, unsigned int length, void* buffer) const { dmxnow_get_slots(dmxBuffer, startAddress, length, buffer); };

    bool setValue(unsigned int address, unsigned char value);                     // Return true if changed
    bool setValues(unsigned int startAddress, unsigned int length, void* buffer); // Return true if changed

    // PHY rate for transmissions (default 802.11b 11 Mbps, see DMXNow.cpp). Can be called before
    // or after begin(). Returns false if ESP-NOW rejects the rate.
    bool setPhyRate(wifi_phy_mode_t phymode, wifi_phy_rate_t rate);

    // Repeat every change once, delayMs later (a separate transmission with its own sequence
    // number and NEW = 0). ESP-NOW broadcasts are not acknowledged or retried; the repeat
    // recovers changes lost to a short disturbance on air, at the cost of twice the airtime
    // while values change (with constant change, e.g. a fade, every packet is sent twice). If
    // the next change comes first, that one is repeated instead. Off by default.
    void setRepeat(bool enable, uint16_t delayMs = DMXNOW_REPEAT_DELAY_MS);
    const bool repeat() const { return (_repeat); };
    const unsigned int txRepeats() const { return (_txRepeats); };   // Repeats sent (in txCount too)

    const unsigned int txCount() const { return (_txCount); };
    const unsigned int txFail() const { return (_txFail); };

    bool debug;
    dmxnow_packet_t dmxNowPacket;
    uint8_t* dmxBuffer;

    static unsigned char wifiChannel;

  private:
    static void _register_new_peer(const esp_now_recv_info_t *info, const uint8_t *data, int len, void *arg);
    bool _transmit(bool changed);
    bool _send(bool changed);             // _transmit() without the lock
    void _transmitRepeatIfDue();

    static ESP_NOW_Broadcast_Peer_Class *_peer;

    static unsigned int _txCount;         // Number of frames sent
    static unsigned int _txFail;          // Number of send failures
    static unsigned long _txMillis;       // Timestamp of last transmission

    static esp_task_wdt_user_handle_t wdt_handle;
    static void (*_transmitCallback)();

    void _dmxTransmitLoop();
    static void _startDMXTransmitThread(void*);

    uint16_t dmxnow_sequence;
    uint8_t _resetPacketsLeft = 0;        // Packets still to send with the RST flag
    bool _repeat = false;
    uint16_t _repeatDelayMs = DMXNOW_REPEAT_DELAY_MS;
    bool _repeatPending = false;          // A change was sent and its repeat is still due
    unsigned long _repeatAtMillis = 0;
    unsigned int _txRepeats = 0;
    TaskHandle_t _dmxTransmitTask;
    std::mutex _transmitLock;
};

#endif