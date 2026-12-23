// SPDX-License-Identifier: 0BSD
// Example code: use, copy and change it freely, no conditions (see examples/LICENSE).

/*
 * DMXNow receiver example: receive DMX universe 1 on WiFi channel 1 and print the first
 * channels whenever a packet arrives (at most every 100 ms).
 *
 * The receiver locks onto the first transmitter that sends its universe, and from then on feeds the
 * ESP32 task watchdog with every packet from it (transmitters repeat the universe at least every
 * 250 ms). setup() sets the watchdog to 20 s: if the transmitter is gone that long, the board
 * restarts and locks onto whichever transmitter it hears next.
 */
#include <DMXNow_Receiver.h>
#include <esp_task_wdt.h>

#define WIFI_CHANNEL  DMXNOW_DEFAULT_WIFI_CHANNEL   // 1; must match the transmitter
#define UNIVERSE      DMXNOW_DEFAULT_UNIVERSE       // 1

DMXNow_Receiver receiver;
volatile bool newValues = false;

void onReceive(bool changed) {   // called for every valid DMXNow packet of our universe
  if (changed) {
    newValues = true;
  }
}

void setup() {
  Serial.begin(115200);

  esp_task_wdt_config_t wdt = { .timeout_ms = 20000, .idle_core_mask = 0x01, .trigger_panic = true };
  esp_task_wdt_reconfigure(&wdt);

  receiver.begin(WIFI_CHANNEL, UNIVERSE, onReceive);
}

void loop() {
  if (newValues) {
    newValues = false;
    Serial.printf("DMX 1-4: %3u %3u %3u %3u  (%u packets)\n",
                  receiver.getValue(1), receiver.getValue(2), receiver.getValue(3), receiver.getValue(4),
                  receiver.rxCount());
  }
  delay(100);
}
