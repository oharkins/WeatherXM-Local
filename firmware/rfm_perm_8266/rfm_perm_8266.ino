// ESP8266 bit-bang: permute wires {14,12,13,15} across SCK/MISO/MOSI/CS to find 0x12
#define PIN_RST 16
int pins[4] = {14, 12, 13, 15};

uint8_t bbRead(uint8_t addr,int sck,int miso,int mosi,int cs){
  pinMode(sck,OUTPUT);pinMode(mosi,OUTPUT);pinMode(cs,OUTPUT);pinMode(miso,INPUT);
  digitalWrite(cs,HIGH);digitalWrite(sck,LOW);delayMicroseconds(5);
  digitalWrite(cs,LOW);delayMicroseconds(2);
  uint8_t cmd=addr&0x7F;
  for(int i=7;i>=0;i--){digitalWrite(mosi,(cmd>>i)&1);delayMicroseconds(1);
    digitalWrite(sck,HIGH);delayMicroseconds(2);digitalWrite(sck,LOW);delayMicroseconds(1);}
  uint8_t v=0;
  for(int i=7;i>=0;i--){digitalWrite(sck,HIGH);delayMicroseconds(1);
    v=(v<<1)|(digitalRead(miso)&1);digitalWrite(sck,LOW);delayMicroseconds(1);}
  digitalWrite(cs,HIGH);delayMicroseconds(2);
  return v;
}
void rst(){pinMode(PIN_RST,OUTPUT);digitalWrite(PIN_RST,LOW);delay(10);digitalWrite(PIN_RST,HIGH);delay(10);}

void setup(){Serial.begin(115200);delay(300);Serial.println("\n=== ESP8266 SPI permutation (wires 14,12,13,15) ===");}
void loop(){
  bool found=false; uint8_t best=0; int bs=0,bm=0,bo=0,bc=0;
  for(int a=0;a<4;a++)for(int b=0;b<4;b++)for(int c=0;c<4;c++)for(int d=0;d<4;d++){
    if(a==b||a==c||a==d||b==c||b==d||c==d)continue;
    rst();
    uint8_t v=bbRead(0x42,pins[a],pins[b],pins[c],pins[d]);
    if(v!=0x00&&v!=0xFF){ best=v; bs=pins[a];bm=pins[b];bo=pins[c];bc=pins[d]; }
    if(v==0x12){Serial.print(">>> 0x12! SCK=");Serial.print(pins[a]);Serial.print(" MISO=");Serial.print(pins[b]);
      Serial.print(" MOSI=");Serial.print(pins[c]);Serial.print(" CS=");Serial.println(pins[d]);found=true;}
  }
  if(!found){ Serial.print("no 0x12. best non-00/FF seen = 0x");Serial.print(best,HEX);
    Serial.print(" (SCK=");Serial.print(bs);Serial.print(" MISO=");Serial.print(bm);Serial.print(" MOSI=");Serial.print(bo);Serial.print(" CS=");Serial.print(bc);Serial.println(")"); }
  delay(3000);
}
