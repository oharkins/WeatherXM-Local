// WL69 locked receiver - ESP8266 + Adafruit RFM9x
// HSPI: SCK=14(D5) MISO=12(D6) MOSI=13(D7); CS=15(D8) RST=16(D0) DIO0=5(D1); EN tied to 3V3
#include <SPI.h>
#include <LoRa.h>
#define PIN_CS  15
#define PIN_RST 16
#define PIN_DIO0 5
void setup(){
  Serial.begin(115200); delay(300);
  Serial.println("\n=== WL69 RX (ESP8266, SF7/BW125) ===");
  LoRa.setPins(PIN_CS, PIN_RST, PIN_DIO0);
  if(!LoRa.begin(915E6)){ Serial.println("LoRa init FAILED"); while(1) delay(10); }
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125000);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.setSyncWord(0x12);
  LoRa.enableCrc();
  LoRa.receive();
  Serial.println("listening for WL69...");
}
void loop(){
  int sz=LoRa.parsePacket();
  if(sz>0){
    Serial.printf("PKT len=%d rssi=%d | ", sz, LoRa.packetRssi());
    while(LoRa.available()){ int b=LoRa.read(); Serial.printf("%02X ", b); }
    Serial.println();
  }
}
