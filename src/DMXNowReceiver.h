// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#ifndef DMXNowReceiver_h
#define DMXNowReceiver_h

#include <atomic>
#include <functional>

#include "Arduino.h"
#include "DMXNow.h"
#include "DMXNowSlots.h"

#include <esp_now.h>
#include <esp_timer.h>

#define DMX_BUFSIZE                   512   // Total number of slots in a DMX universe
#define DMXNOW_WIFI_CHANNEL_AUTO        0   // begin(): scan channels 1..13 for a transmitter
#define DMXNOW_SCAN_CHANNEL_MIN         1
#define DMXNOW_SCAN_CHANNEL_MAX        13
#define DMXNOW_SCAN_DWELL_MS          300   // per channel; transmitters send at least every 250 ms
#define DMXNOW_LOSS_TIMEOUT_MS      15000   // search again after this long without data (setLossTimeout)

const uint8_t INVALID_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00}; 

// Uses the WiFi driver and ESP-NOW directly (esp_wifi, esp_now), not Arduino's WiFi and ESP_NOW
// libraries: a receiver needs no IP stack, and without them the firmware is ~200 KB smaller.
class DMXNowReceiver
{
  public:
    DMXNowReceiver();

    // channel 1..13, or 0 (the default): scan channels 1..13 (DMXNOW_SCAN_DWELL_MS each, over and
    // over) until a transmitter sending this universe is heard, then stay on its channel (wifiChannel).
    //
    // Waits until a transmitter is found, however long that takes. searchCallback is called about
    // 100 times a second meanwhile: return true to go on. Returns false, with the radio off,
    // - if searchCallback returns false,
    // - if WiFi or ESP-NOW does not start.
    bool begin(uint8_t channel = DMXNOW_WIFI_CHANNEL_AUTO, uint16_t universe = DMXNOW_DEFAULT_UNIVERSE,
               std::function<bool()> searchCallback = nullptr);

    // Call receiveCallback for every valid packet of this universe, in the WiFi task: keep it short.
    // changed: at least one slot has a new value (transmitters also repeat the universe when nothing
    // changes). Set it before begin(). A sketch that looks in loop() can use hasNewValues() instead.
    void onReceive(std::function<void(bool changed)> receiveCallback) { _receiveCallback = receiveCallback; };

    // Give up the transmitter when nothing has arrived from it for this long (0: never), and search
    // for one in the background, as in begin(): with channel 0 on all channels, otherwise on the
    // configured one. isLocked() is false until one is found; the last values stay readable.
    // Every other step of that scan goes back to the last transmitter's channel: a receiver that was
    // only out of range has values again within about 0.6 s, however long it was away.
    void setLossTimeout(unsigned long ms) { _lossTimeout = ms; };

    // False if the receiver has a fault that only a restart can fix. There is nothing to check for
    // the ESP32's own radio, so this is always true; it is here to match WirelessDMXReceiver.
    bool isHealthy() const { return (true); };

    bool scanning() const { return (_scanning); };   // channel 0, and looking for a transmitter

    // True if at least one slot of the universe has changed since the last call, and the first time
    // after begin(). Repeated data without a change does not count.
    bool hasNewValues() { return _newValues.exchange(false); };

    // DMX addresses are 1..512. Addresses outside that range read as 0.
    uint8_t getValue(unsigned int address) const { return dmxnow_get_slot(dmxBuffer, address); };
    // Copies slots that all come from the same packet: the receive callback (core 0) cannot
    // write the buffer while this copies. Read several slots with one getValues() call, not
    // with getValue() one by one, when they must belong together (e.g. the pixels of a strip).
    void getValues(unsigned int startAddress, unsigned int length, void* buffer) const;

    // Receiving from a transmitter: true after its first few valid packets, false once it is given
    // up (setLossTimeout).
    const bool isLocked() const { return(_haveXmtr && (_rxSinceLock > 3)); };
    const unsigned char* getXmtr() const { return (_haveXmtr ? _xmtr : (const unsigned char*) &INVALID_MAC); };
    int rssi() const { return (_rssi); };   // dBm, of the last packet from the transmitter (0: none yet)

    unsigned long lastRxMillis() const { return (_lastRxMillis); };   // millis() at the last valid packet

    unsigned int rxCount() const { return (_rxCount); };
    unsigned int rxInvalid() const { return (_rxInvalid); };
    unsigned int rxSeqErrors() const { return (_rxSeqErrors); };
    unsigned int rxWrongUniverse() const { return (_rxWrongUniverse); };

    uint8_t dmxBuffer[DMX_BUFSIZE];
    bool debug = false;

    static unsigned char wifiChannel;
    static uint16_t dmxUniverse;

  
  private:
    // Static, because ESP-NOW has one receive callback: only one receiver per device is supported.
    static void _onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len);
    static bool _lockTransmitter(const esp_now_recv_info_t *info, const uint8_t *data, int len);
    static void _searchTick(void *arg);
    static bool _start();
    static void _stop();

    static uint8_t* _dmxBuffer;           // dmxBuffer of the instance that called begin()
    static portMUX_TYPE _bufferLock;      // receive callback (writes) vs. getValues() (reads)
    static uint8_t _xmtr[6];              // the transmitter this receiver locked to
    static volatile bool _haveXmtr;
    static volatile int _rssi;
    static uint16_t _expectedSequence;
    static volatile unsigned int _rxSinceLock;     // valid packets from this transmitter
    static volatile unsigned long _lastRxMillis;
    static volatile unsigned long _lossTimeout;

    static bool _autoChannel;             // begin() with channel 0
    static volatile bool _scanning;
    static uint8_t _scanChannel;          // where the scan is, apart from its visits to _homeChannel
    static uint8_t _homeChannel;          // the last transmitter's channel, 0: none yet
    static uint8_t _radioChannel;         // the channel the radio is set to (search timer only)
    static esp_timer_handle_t _searchTimer;
    static portMUX_TYPE _searchLock;      // search timer vs. receive callback: _scanning, wifiChannel

    static unsigned int _rxCount;         // Number of frames received
    static unsigned int _rxInvalid;       // Number of frames with invalid header
    static unsigned int _rxSeqErrors;     // Number of times we detected a gap in sequence numbers
    static unsigned int _rxWrongUniverse; // Number of packets received on a different DMX universe

    static std::function<void(bool changed)> _receiveCallback;
    static std::atomic<bool> _newValues;  // hasNewValues()
};

#endif