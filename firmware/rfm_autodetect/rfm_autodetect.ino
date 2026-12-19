// Permute the 4 known SPI wires {18,19,23,5} across roles SCK/MISO/MOSI/CS to find 0x12
#define PIN_RST 22
#define PIN_EN  15
int pins[4] = {18, 19, 23, 5};
int perm[4];
bool used[4];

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

void setup(){
  Serial.begin(115200);delay(300);
  pinMode(PIN_EN,OUTPUT);digitalWrite(PIN_EN,HIGH);
  Serial.println("\n=== SPI role permutation (wires 18,19,23,5) ===");
}
void loop(){
  bool found=false;
  // generate all 24 permutations
  for(int a=0;a<4;a++)for(int b=0;b<4;b++)for(int c=0;c<4;c++)for(int d=0;d<4;d++){
    if(a==b||a==c||a==d||b==c||b==d||c==d)continue;
    int sck=pins[a],miso=pins[b],mosi=pins[c],cs=pins[d];
    rst();
    uint8_t v=bbRead(0x42,sck,miso,mosi,cs);
    if(v==0x12){
      Serial.print(">>> 0x12! SCK=");Serial.print(sck);
      Serial.print(" MISO=");Serial.print(miso);
      Serial.print(" MOSI=");Serial.print(mosi);
      Serial.print(" CS=");Serial.println(cs);
      found=true;
    }
  }
  if(!found)Serial.println("no 0x12 in any of 24 role permutations -> a wire isn't on the radio pad, or RST(22) stuck");
  delay(3000);
}
