// SPDX-License-Identifier: 0BSD
// Example code: use, copy and change it freely, no conditions (see examples/LICENSE).

/*
 * The shortest DMXNow receiver: print DMX channel 1 of universe 1, ten times a second.
 *
 * begin() scans all WiFi channels and waits until it has found a transmitter. The Receiver example
 * shows more: a fixed WiFi channel, printing only changes, and noticing that the transmitter is gone.
 */
#include <DMXNowReceiver.h>

DMXNowReceiver receiver;

void setup() {
  Serial.begin(115200);
  receiver.begin();
}

void loop() {
  Serial.println(receiver.getValue(1));   // 0..255. To dim an LED: analogWrite(LED_PIN, receiver.getValue(1));
  delay(100);
}
