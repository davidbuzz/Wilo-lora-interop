/* SX1280 peer for the ESP32-S3 software LoRa modem. Needs RadioLib 8.0.0 or later.
 * Prints every packet it receives, and sends one every 5 seconds.
 * Set the four pins for your module. SX1281 and SX1280PA boards work the same. */
#include <RadioLib.h>
SX1280 radio = new Module(10 /*NSS*/, 2 /*DIO1*/, 3 /*NRST*/, 9 /*BUSY*/);
volatile bool ready = false;
#if defined(ESP32) || defined(ESP8266)
IRAM_ATTR
#endif
void onPacket() { ready = true; }
void setup() {
  Serial.begin(115200);
  delay(2000);
  ConfigLoRa_t c;
  c.frequency = 2439500000UL;  // ESP32 "/chan 6"
  c.bandwidth = 812500;        // ESP32 "/bw 812"
  c.spreadingFactor = 7;
  c.codingRate = 5;
  c.syncWord = 0x12;
  c.power = 0;                 // dBm. Keep low on the bench
  c.preambleLength = 12;
  int state = radio.begin(c);  // explicit header, CRC on, standard IQ
  Serial.printf("SX1280 begin: %d\n", state);
  radio.setIrqAction(onPacket);
  radio.startReceive();
}
void loop() {
  static unsigned long last = 0, count = 0;
  if (ready) {
    ready = false;
    String text;
    int state = radio.readData(text);
    Serial.printf("RX state=%d rssi=%.1f snr=%.1f %s\n", state, radio.getRSSI(), radio.getSNR(), text.c_str());
    radio.startReceive();
  }
  if (millis() - last > 5000) {
    last = millis();
    String text = "SX1280 says hello " + String(count++);
    int state = radio.transmit(text);
    Serial.printf("TX state=%d\n", state);
    ready = false;
    radio.startReceive();
  }
}
