// WL69 locked receiver - Feather M0 RFM95 - 915 SF7 BW125 CR4/5 sync0x12 CRC
#include <SPI.h>
#include <LoRa.h>
#define RFM95_CS 8
#define RFM95_RST 4
#define RFM95_INT 3
void setup(){
  Serial.begin(115200); unsigned long t=millis(); while(!Serial&&millis()-t<3000){}
  Serial.println("\n=== WL69 locked RX (SF7/BW125) ===");
  LoRa.setPins(RFM95_CS, RFM95_RST, RFM95_INT);
  if(!LoRa.begin(915E6)){ Serial.println("init FAILED"); while(1){} }
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125000);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.setSyncWord(0x12);
  LoRa.enableCrc();
  LoRa.receive();
  Serial.println("listening...");
}
void loop(){
  int sz=LoRa.parsePacket();
  if(sz>0){
    Serial.print("t="); Serial.print(millis());
    Serial.print(" len="); Serial.print(sz);
    Serial.print(" rssi="); Serial.print(LoRa.packetRssi());
    Serial.print(" | ");
    while(LoRa.available()){ int b=LoRa.read(); if(b<16)Serial.print('0'); Serial.print(b,HEX); Serial.print(' '); }
    Serial.println();
  }
}
