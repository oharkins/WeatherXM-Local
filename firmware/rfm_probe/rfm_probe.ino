#include <SPI.h>
#define PIN_SCK 18
#define PIN_MISO 19
#define PIN_MOSI 23
#define PIN_CS  5
#define PIN_RST 22
#define PIN_EN  15

uint8_t readReg(uint8_t addr){
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(addr & 0x7F);        // read: MSB=0
  uint8_t v = SPI.transfer(0x00);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  return v;
}

void setup(){
  Serial.begin(115200); delay(300);
  Serial.println("\n=== RFM9x SPI probe ===");
  pinMode(PIN_EN, OUTPUT);  digitalWrite(PIN_EN, HIGH);   // enable radio reg
  pinMode(PIN_CS, OUTPUT);  digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_RST, OUTPUT);
  // SX127x reset: active low pulse, then release high
  digitalWrite(PIN_RST, LOW);  delay(10);
  digitalWrite(PIN_RST, HIGH); delay(10);
  SPI.begin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CS);
  Serial.println("EN=15 HIGH, RST=22 pulsed, SPI 18/19/23 CS=5");
}
void loop(){
  uint8_t ver = readReg(0x42);      // RegVersion: 0x12 = SX1276
  Serial.print("RegVersion(0x42) = 0x");
  if(ver<16)Serial.print('0'); Serial.print(ver,HEX);
  Serial.println(ver==0x12 ? "  <-- RADIO OK" : (ver==0x00?"  (0x00: no MISO/unpowered)":(ver==0xFF?"  (0xFF: SCK/MOSI/CS not reaching radio)":"  (unexpected)")));
  delay(1000);
}
