// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#ifndef DMXNow_h
#define DMXNow_h

#include "ESP32_NOW.h"

#include "DMXNow_Packet.h"   // Packet layout and checks (no Arduino dependencies)

// Out-of-the-box settings, shared by the transmitter sketch and by receivers (e.g. dmxGadget),
// so a transmitter and a receiver with default settings work together.
#define DMXNOW_DEFAULT_WIFI_CHANNEL     1
#define DMXNOW_DEFAULT_UNIVERSE         1

extern esp_now_rate_config_t dmxnow_rate_config;

#endif
