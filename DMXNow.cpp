// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at
// https://mozilla.org/MPL/2.0/.

#include "DMXNow.h"

// PHY rate the transmitter sends at (receivers decode any rate). Default: 802.11b 11 Mbps
// (CCK, short preamble). On a busy 2.4 GHz channel the OFDM rates (802.11g and HT, including
// the HT20 MCS1 SGI used before) lost ~2-3% of packets, the 802.11b rates 0-0.7%. Airtime per
// full-universe packet: 11 Mbps ~0.52 ms, HT20 MCS1 SGI ~0.35 ms (2.3% vs 1.5% of the air at
// 44 packets/s). 1 Mbps is the most robust but takes ~4.8 ms per packet.
// Change it with DMXNow_Transmitter::setPhyRate().
esp_now_rate_config_t dmxnow_rate_config = {
  .phymode = WIFI_PHY_MODE_11B,
  .rate = WIFI_PHY_RATE_11M_S,
  .ersu = false,
  .dcm = false
};
