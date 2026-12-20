// SPDX-License-Identifier: 0BSD
// Example code: use, copy and change it freely, no conditions (see examples/LICENSE).

/*
 * DMXNow transmitter example: fade DMX channel 1 of universe 1 up and down, on WiFi channel 11.
 *
 * Every change is sent at once; the transmitter also repeats the universe every 250 ms when
 * nothing changes. For a real transmitter (sACN over Ethernet in, DMXNow out) see
 * DMXNow-Transmitter/DMXNow-Transmitter.ino in this library.
 */
#include <DMXNow_Transmitter.h>

#define WIFI_CHANNEL  DMXNOW_DEFAULT_WIFI_CHANNEL   // 1; receivers must use the same channel
#define UNIVERSE      DMXNOW_DEFAULT_UNIVERSE       // 1

DMXNow_Transmitter transmitter;

void setup() {
  Serial.begin(115200);
  transmitter.begin(WIFI_CHANNEL, UNIVERSE);
}

void loop() {
  static int level = 0, step = 5;

  transmitter.setValue(1, level);   // DMX address 1..512
  level += step;
  if (level <= 0 || level >= 255) {
    step = -step;
    level = constrain(level, 0, 255);
  }
  delay(40);                        // ~25 changes per second
}
