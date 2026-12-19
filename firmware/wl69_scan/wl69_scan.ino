// WL69 LoRa promiscuous scanner - Adafruit Feather M0 RFM95 (900MHz)
#include <SPI.h>
#include <LoRa.h>

#define RFM95_CS   8
#define RFM95_RST  4
#define RFM95_INT  3
#define FREQ_HZ    915000000L

// Sweep space seeded from gateway firmware defaults
int sfList[]  = {7, 9, 10, 12};
long bwList[] = {125000, 500000, 250000};
int sfN = 4, bwN = 3;
int sfi = 0, bwi = 0;
unsigned long dwellMs = 25000;   // ~> sensor TX interval
unsigned long lastHop = 0;
int syncWord = 0x12;             // SX127x private default; Fine Offset likely

void applyConfig() {
  LoRa.idle();
  LoRa.setSpreadingFactor(sfList[sfi]);
  LoRa.setSignalBandwidth(bwList[bwi]);
  LoRa.setCodingRate4(5);        // 4/5
  LoRa.setPreambleLength(8);
  LoRa.setSyncWord(syncWord);
  LoRa.enableCrc();
  LoRa.receive();                // explicit header, continuous RX
  Serial.print("[CFG] "); Serial.print(FREQ_HZ/1000000.0,1);
  Serial.print("MHz SF"); Serial.print(sfList[sfi]);
  Serial.print(" BW"); Serial.print(bwList[bwi]/1000);
  Serial.print("k CR4/5 sync0x"); Serial.print(syncWord,HEX);
  Serial.println(" CRC-on");
}

void setup() {
  Serial.begin(115200);
  unsigned long t=millis(); while(!Serial && millis()-t<4000){}
  Serial.println("\n=== WL69 LoRa scanner ===");
  LoRa.setPins(RFM95_CS, RFM95_RST, RFM95_INT);
  if (!LoRa.begin(FREQ_HZ)) { Serial.println("LoRa init FAILED - radio/pins?"); while(1){} }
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
    while (LoRa.available()) {
      int b = LoRa.read();
      if (b<16) Serial.print('0');
      Serial.print(b, HEX); Serial.print(' ');
    }
    Serial.println();
  }
  if (millis() - lastHop > dwellMs) {
    lastHop = millis();
    bwi++; if (bwi>=bwN){ bwi=0; sfi++; if(sfi>=sfN) sfi=0; }
    applyConfig();
  }
}
