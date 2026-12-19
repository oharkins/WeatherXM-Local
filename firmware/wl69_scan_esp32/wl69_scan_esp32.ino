// WL69 LoRa promiscuous scanner - ESP32 + Adafruit RFM9x (900MHz)
#include <SPI.h>
#include <LoRa.h>

// ---- ESP32 <-> RFM9x pin map ----
#define PIN_SCK   18
#define PIN_MISO  19
#define PIN_MOSI  23
#define PIN_CS     5
#define PIN_RST   22
#define PIN_DIO0  26
#define PIN_EN    15     // radio regulator enable - must be HIGH
#define FREQ_HZ   915000000L

// Sweep space seeded from gateway firmware defaults
int  sfList[] = {7, 9, 10, 12};
long bwList[] = {125000, 500000, 250000};
int  sfN = 4, bwN = 3, sfi = 0, bwi = 0;
int  syncWord = 0x12;            // SX127x private default; Fine Offset likely
unsigned long dwellMs = 25000, lastHop = 0;

void applyConfig() {
  LoRa.idle();
  LoRa.setSpreadingFactor(sfList[sfi]);
  LoRa.setSignalBandwidth(bwList[bwi]);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.setSyncWord(syncWord);
  LoRa.enableCrc();
  LoRa.receive();
  Serial.print("[CFG] "); Serial.print(FREQ_HZ/1000000.0,1);
  Serial.print("MHz SF"); Serial.print(sfList[sfi]);
  Serial.print(" BW"); Serial.print(bwList[bwi]/1000);
  Serial.print("k CR4/5 sync0x"); Serial.print(syncWord,HEX);
  Serial.println(" CRC-on");
}

void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(PIN_EN, OUTPUT); digitalWrite(PIN_EN, HIGH);  // power the radio
  delay(50);
  Serial.println("\n=== WL69 LoRa scanner (ESP32) ===");
  SPI.begin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CS);
  LoRa.setPins(PIN_CS, PIN_RST, PIN_DIO0);
  if (!LoRa.begin(FREQ_HZ)) { Serial.println("LoRa init FAILED - wiring/EN?"); while(1) delay(10); }
  Serial.println("LoRa radio OK");
  applyConfig();
  lastHop = millis();
}

void loop() {
  int sz = LoRa.parsePacket();
  if (sz > 0) {
    Serial.print(">>> PKT len="); Serial.print(sz);
    Serial.print(" RSSI="); Serial.print(LoRa.packetRssi());
    Serial.print(" SNR="); Serial.print(LoRa.packetSnr(),1);
    Serial.print(" @SF"); Serial.print(sfList[sfi]);
    Serial.print("/BW"); Serial.print(bwList[bwi]/1000); Serial.print("k  ");
    while (LoRa.available()) { int b=LoRa.read(); if(b<16)Serial.print('0'); Serial.print(b,HEX); Serial.print(' '); }
    Serial.println();
  }
  if (millis() - lastHop > dwellMs) {
    lastHop = millis();
    bwi++; if (bwi>=bwN){ bwi=0; sfi++; if(sfi>=sfN) sfi=0; }
    applyConfig();
  }
}
