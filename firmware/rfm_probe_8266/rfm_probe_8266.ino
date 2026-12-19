// RFM9x SPI version probe - ESP8266 (HSPI: SCK=14 MISO=12 MOSI=13)
#include <SPI.h>
#define PIN_CS  15   // D8
#define PIN_RST 16   // D0
#define PIN_DIO0 5   // D1

uint8_t readReg(uint8_t addr){
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(addr & 0x7F);
  uint8_t v = SPI.transfer(0x00);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  return v;
}
void setup(){
  Serial.begin(115200); delay(300);
  Serial.println("\n=== RFM9x SPI probe (ESP8266 HSPI) ===");
  pinMode(PIN_CS, OUTPUT);  digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_RST, OUTPUT);
  digitalWrite(PIN_RST, LOW);  delay(10);
  digitalWrite(PIN_RST, HIGH); delay(10);
  SPI.begin();   // HSPI 14/12/13, CS manual on 15
  Serial.println("CS=15(D8) RST=16(D0) SCK=14(D5) MISO=12(D6) MOSI=13(D7)");
}
void loop(){
  uint8_t ver = readReg(0x42);
  Serial.print("RegVersion(0x42) = 0x");
  if(ver<16)Serial.print('0'); Serial.print(ver,HEX);
  Serial.println(ver==0x12 ? "  <-- RADIO OK" : (ver==0x00?"  (0x00: no MISO/unpowered)":(ver==0xFF?"  (0xFF: SCK/MOSI/CS not reaching radio)":"  (unexpected)")));
  delay(1000);
}
