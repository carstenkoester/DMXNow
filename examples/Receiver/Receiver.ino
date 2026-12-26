// SPDX-License-Identifier: 0BSD
// Example code: use, copy and change it freely, no conditions (see examples/LICENSE).

/*
 * DMXNow receiver example: receive DMX universe 1 on WiFi channel 1 and print the first
 * channels whenever a packet arrives (at most every 100 ms).
 *
 * begin() waits for the first transmitter that sends the universe. When that transmitter has been
 * gone for 15 s (setLossTimeout()), the receiver looks for a new one in the background, and isLocked()
 * is false until it has one. The last values stay readable.
 */
#include <DMXNowReceiver.h>

#define WIFI_CHANNEL  DMXNOW_DEFAULT_WIFI_CHANNEL   // 1; must match the transmitter
#define UNIVERSE      DMXNOW_DEFAULT_UNIVERSE       // 1

DMXNowReceiver receiver;
volatile bool newValues = false;

void onReceive(bool changed) {   // called for every valid DMXNow packet of our universe
  if (changed) {
    newValues = true;
  }
}

void setup() {
  Serial.begin(115200);

  if (!receiver.begin(WIFI_CHANNEL, UNIVERSE, onReceive)) {
    Serial.println("WiFi did not start");
  }
}

void loop() {
  static bool wasLocked = true;
  if (receiver.isLocked() != wasLocked) {
    wasLocked = receiver.isLocked();
    Serial.println(wasLocked ? "Receiving" : "No transmitter, searching");
  }
  if (newValues) {
    newValues = false;
    Serial.printf("DMX 1-4: %3u %3u %3u %3u  (%u packets)\n",
                  receiver.getValue(1), receiver.getValue(2), receiver.getValue(3), receiver.getValue(4),
                  receiver.rxCount());
  }
  delay(100);
}
