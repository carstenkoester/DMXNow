// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#include "DMXNow_Receiver.h"
#include <esp_task_wdt.h>

#include "WiFi.h"

uint16_t DMXNow_Receiver::ESP_NOW_Peer_Class::_expected_sequence = 0;

static void debugDumpPacket(const char* title, const void* data, const unsigned int len) {
  const unsigned char* buf = (const unsigned char*) data;

  Serial.printf("%s len %d:", title, len);
  for (int i=0; i<len; i++) {
    if (!((i)%32)) {
      Serial.printf("\n%04x:", i);
    }

    if (!((i)%8)) {
      Serial.printf(" ");
    }

    Serial.printf(" %02x", buf[i]);
  }
  Serial.printf("\n");
}

DMXNow_Receiver::ESP_NOW_Peer_Class::ESP_NOW_Peer_Class(const uint8_t *mac_addr, uint8_t channel, wifi_interface_t iface, const uint8_t *lmk, uint8_t* dmxBuffer) : ESP_NOW_Peer(mac_addr, channel, iface, lmk)
{
  _dmxBuffer = dmxBuffer;
}

void DMXNow_Receiver::ESP_NOW_Peer_Class::onReceive(const uint8_t *data, size_t len, bool broadcast)
{
  // debugDumpPacket("DMXNOW RX", data, len);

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

  if (dmxnow_sequence_gap(&hdr, _expected_sequence)) {
    _rxSeqErrors++;
    if (hdr.sequence < _expected_sequence) {
      Serial.printf("exp %d got %d delta %d\n",  _expected_sequence, hdr.sequence, hdr.sequence - _expected_sequence);
    }
  }

  dmxnow_apply_packet(_dmxBuffer, data, &hdr);

  // Housekeeping: Invoke callback function, reset WDT, increment statistics
  if (_receiveCallback) {
    _receiveCallback();
  }
  esp_task_wdt_reset_user(wdt_handle);
  _rxCount++;
  _expected_sequence = hdr.sequence + 1;
}

bool DMXNow_Receiver::ESP_NOW_Peer_Class::add_peer()
{
  if (!add()) {
    log_e("Failed to register the broadcast peer");
    return false;
  }
  esp_task_wdt_add_user("DMXNow_Broadcast_Receiver", &wdt_handle);
  Serial.printf("Added WDT user\n");
  return true;
}