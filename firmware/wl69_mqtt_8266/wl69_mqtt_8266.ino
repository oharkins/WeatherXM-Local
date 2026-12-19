/*
 * WL69 LoRa Weather Station -> MQTT bridge (ESP8266 + Adafruit RFM9x)
 * With Home Assistant MQTT Auto-Discovery
 *
 * Skips ESPHome entirely. Uses the proven arduino-LoRa (sandeepmistry) receive
 * path plus PubSubClient to publish all decoded weather data to MQTT, with HA
 * discovery so the entities appear automatically.
 *
 * Why this exists: the ESPHome sx127x component wouldn't deliver packets on the
 * ESP8266, but bare-metal arduino-LoRa receives fine on the same wiring. This
 * firmware is that known-good receiver + WiFi + MQTT.
 *
 * Wiring (ESP8266 / NodeMCU labels) — same as the bare-metal receiver:
 *   SCK=GPIO14(D5)  MISO=GPIO12(D6)  MOSI=GPIO13(D7)   (fixed HSPI)
 *   CS=GPIO15(D8)   RST=GPIO16(D0)   DIO0=GPIO5(D1)
 *   RFM9x EN -> 3V3,  VIN -> 3V3,  GND -> GND
 *
 * LoRa PHY (reverse-engineered, validated): 915 MHz, SF7, BW 125 kHz, CR 4/5,
 *   sync 0x12, preamble 8, explicit header, CRC on.
 *
 * MQTT topics (publish):
 *   wl69/weather/temperature   °F
 *   wl69/weather/humidity      %RH   (exact < 25.5%, see note)
 *   wl69/weather/wind_speed    raw (unit TBD)
 *   wl69/weather/wind_gust     raw
 *   wl69/weather/wind_dir      degrees
 *   wl69/weather/illuminance   lux
 *   wl69/weather/uv_index
 *   wl69/weather/rain          cumulative tick count
 *   wl69/weather/rssi          dBm
 *   wl69/weather/availability  online | offline  (retained, LWT)
 *
 * Libraries (Library Manager): "LoRa" by Sandeep Mistry, "PubSubClient" by Nick O'Leary.
 * Board: "LOLIN(WeMos) D1 R2 & mini" / "NodeMCU 1.0" (esp8266 core).
 */

#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <SPI.h>
#include <LoRa.h>
#include "arduino_secrets.h"   // gitignored: SECRET_WIFI_PASS / SECRET_MQTT_USER / SECRET_MQTT_PASS

// ============== CONFIG ==============
const char* WIFI_SSID = "smarthome";          // not secret
const char* WIFI_PASS = SECRET_WIFI_PASS;

const char* MQTT_BROKER = "10.58.82.15";           // your Mosquitto (same broker as the Opta)
const int   MQTT_PORT   = 1883;
const char* MQTT_USER   = SECRET_MQTT_USER;
const char* MQTT_PASS   = SECRET_MQTT_PASS;

// Device identity (Home Assistant)
const char* DEVICE_NAME = "WL69 Weather Station";
const char* DEVICE_ID   = "wl69_weather";
const char* MANUFACTURER = "Fine Offset";
const char* MODEL        = "WL69BN (LoRa)";

// Only accept frames from this station (big-endian device id in bytes [3..6])
const uint32_t WL69_DEVICE_ID = 0x00003096UL;

// ============== PINS ==============
#define PIN_CS   15   // D8
#define PIN_RST  16   // D0
#define PIN_DIO0 5    // D1
#define FREQ_HZ  915000000L

// ============== TOPICS ==============
#define BASE "wl69/weather/"
const char* T_TEMP   = BASE "temperature";
const char* T_HUM    = BASE "humidity";
const char* T_WSPD   = BASE "wind_speed";
const char* T_WGUST  = BASE "wind_gust";
const char* T_WDIR   = BASE "wind_dir";
const char* T_LUX    = BASE "illuminance";
const char* T_SOLAR  = BASE "solar";
const char* T_UV     = BASE "uv_index";
const char* T_RAIN   = BASE "rain";
const char* T_RSSI   = BASE "rssi";
const char* T_AVAIL  = BASE "availability";

WiFiClient net;
PubSubClient mqtt(net);

unsigned long lastReconnect = 0;
const unsigned long RECONNECT_INTERVAL = 5000;

// ---- helpers ----
void pub(const char* topic, const String& val, bool retain = false) {
  if (mqtt.connected()) mqtt.publish(topic, val.c_str(), retain);
}

// One HA discovery sensor config. `extra` adds device_class/unit/etc as JSON fragments.
void haSensor(const char* comp, const char* objid, const char* name,
              const char* stateTopic, const String& extra) {
  String cfgTopic = String("homeassistant/") + comp + "/" + DEVICE_ID + "_" + objid + "/config";
  String j = "{";
  j += "\"name\":\"" + String(name) + "\",";
  j += "\"uniq_id\":\"" + String(DEVICE_ID) + "_" + objid + "\",";
  j += "\"stat_t\":\"" + String(stateTopic) + "\",";
  j += "\"avty_t\":\"" + String(T_AVAIL) + "\",\"pl_avail\":\"online\",\"pl_not_avail\":\"offline\",";
  if (extra.length()) j += extra + ",";
  j += "\"dev\":{\"ids\":[\"" + String(DEVICE_ID) + "\"],\"name\":\"" + String(DEVICE_NAME) +
       "\",\"mf\":\"" + String(MANUFACTURER) + "\",\"mdl\":\"" + String(MODEL) + "\"}";
  j += "}";
  mqtt.publish(cfgTopic.c_str(), j.c_str(), true);   // retained
  delay(40);
}

void sendDiscovery() {
  mqtt.setBufferSize(512);
  haSensor("sensor", "temperature", "Temperature", T_TEMP,
           "\"unit_of_meas\":\"\\u00b0F\",\"dev_cla\":\"temperature\",\"stat_cla\":\"measurement\"");
  // Humidity entity intentionally REMOVED: full RH needs the high byte, which
  // lives in the encrypted tail and isn't decodable yet (only <25.5% is correct).
  // Publish an empty retained config to DELETE any previously-discovered entity.
  mqtt.publish("homeassistant/sensor/wl69_weather_humidity/config", "", true);
  delay(40);
  // wind speed/gust in m/s (confirmed against the base-station display)
  haSensor("sensor", "wind_speed", "Wind Speed", T_WSPD,
           "\"unit_of_meas\":\"m/s\",\"dev_cla\":\"wind_speed\",\"stat_cla\":\"measurement\"");
  haSensor("sensor", "wind_gust", "Wind Gust", T_WGUST,
           "\"unit_of_meas\":\"m/s\",\"dev_cla\":\"wind_speed\",\"stat_cla\":\"measurement\"");
  haSensor("sensor", "wind_dir", "Wind Direction", T_WDIR,
           "\"unit_of_meas\":\"\\u00b0\",\"icon\":\"mdi:compass\",\"stat_cla\":\"measurement\"");
  haSensor("sensor", "illuminance", "Illuminance", T_LUX,
           "\"unit_of_meas\":\"lx\",\"dev_cla\":\"illuminance\",\"stat_cla\":\"measurement\"");
  haSensor("sensor", "solar", "Solar Radiation", T_SOLAR,
           "\"unit_of_meas\":\"W/m\\u00b2\",\"dev_cla\":\"irradiance\",\"stat_cla\":\"measurement\"");
  haSensor("sensor", "uv_index", "UV Index", T_UV,
           "\"icon\":\"mdi:weather-sunny-alert\",\"stat_cla\":\"measurement\"");
  haSensor("sensor", "rain", "Rain Count", T_RAIN,
           "\"unit_of_meas\":\"ticks\",\"icon\":\"mdi:weather-rainy\",\"stat_cla\":\"total_increasing\"");
  haSensor("sensor", "rssi", "Signal RSSI", T_RSSI,
           "\"unit_of_meas\":\"dBm\",\"dev_cla\":\"signal_strength\",\"stat_cla\":\"measurement\",\"ent_cat\":\"diagnostic\"");
  Serial.println(F("HA discovery sent."));
}

void connectMQTT() {
  if (WiFi.status() != WL_CONNECTED) return;
  Serial.print(F("MQTT connecting... "));
  // clientId, user, pass, willTopic, willQos, willRetain, willMsg
  if (mqtt.connect(DEVICE_ID, MQTT_USER, MQTT_PASS, T_AVAIL, 1, true, "offline")) {
    Serial.println(F("connected"));
    mqtt.publish(T_AVAIL, "online", true);
    sendDiscovery();
  } else {
    Serial.print(F("failed rc=")); Serial.println(mqtt.state());
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println(F("\n=== WL69 -> MQTT bridge (ESP8266) ==="));

  // LoRa radio (same config as the proven bare-metal receiver)
  LoRa.setPins(PIN_CS, PIN_RST, PIN_DIO0);
  if (!LoRa.begin(FREQ_HZ)) { Serial.println(F("LoRa init FAILED")); while (1) delay(10); }
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125000);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.setSyncWord(0x12);
  LoRa.enableCrc();
  LoRa.receive();
  Serial.println(F("LoRa OK, listening."));

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setBufferSize(512);
}

void handlePacket(int sz) {
  uint8_t d[64];
  int n = 0;
  while (LoRa.available() && n < (int)sizeof(d)) d[n++] = (uint8_t)LoRa.read();
  int rssi = LoRa.packetRssi();
  // DIAGNOSTIC: full raw hex (for humidity-MSB hunt). Harmless; remove later.
  { String hx; char b[4]; for (int i = 0; i < n; i++) { sprintf(b, "%02X ", d[i]); hx += b; }
    Serial.print(F("RAW ")); Serial.println(hx); }
  if (n < 25) return;

  // validate frame + device id
  if (!(d[0] == 0x1B && d[1] == 0x41 && d[2] == 0x69)) return;
  uint32_t id = ((uint32_t)d[3] << 24) | ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 8) | d[6];
  if (id != WL69_DEVICE_ID) return;

  float temp_f  = (((uint16_t)d[14] << 8) | d[15]) / 160.0f;
  float humidity = d[16] / 10.0f;               // low byte only: exact < 25.5% RH (MSB in encrypted tail)
  float wspeed  = d[17] / 10.0f;                // m/s  (confirmed vs display: byte 10 -> 1.0 m/s)
  float wgust   = d[18] / 10.0f;                // m/s
  int   wdir    = d[19];
  uint16_t lraw = ((uint16_t)d[20] << 8) | d[21];   // raw ~0.1-lux units
  uint32_t lux  = (uint32_t)lraw * 10;              // true lux
  float   solar = lraw / 12.67f;                    // W/m²  (Fine Offset: lux = W/m² * 126.7)
  float uv      = d[22] / 10.0f;
  uint16_t rain = ((uint16_t)d[23] << 8) | d[24];

  Serial.printf("RX T=%.1fF RH=%.1f%% wind=%.1f/%.1fm/s@%d lux=%lu solar=%.1f uv=%.1f rain=%u rssi=%d\n",
                temp_f, humidity, wspeed, wgust, wdir, (unsigned long)lux, solar, uv, rain, rssi);

  pub(T_TEMP,  String(temp_f, 1));
  // humidity NOT published — see sendDiscovery() (MSB in encrypted tail, undecoded)
  pub(T_WSPD,  String(wspeed, 1));
  pub(T_WGUST, String(wgust, 1));
  pub(T_WDIR,  String(wdir));
  pub(T_SOLAR, String(solar, 1));
  pub(T_LUX,   String(lux));
  pub(T_UV,    String(uv, 1));
  pub(T_RAIN,  String(rain));
  pub(T_RSSI,  String(rssi));
}

void loop() {
  // LoRa receive (highest priority — works even if network is down)
  int sz = LoRa.parsePacket();
  if (sz > 0) handlePacket(sz);

  // WiFi auto-reconnects via the SDK; just manage MQTT
  if (WiFi.status() == WL_CONNECTED) {
    if (!mqtt.connected()) {
      unsigned long now = millis();
      if (now - lastReconnect >= RECONNECT_INTERVAL) { lastReconnect = now; connectMQTT(); }
    } else {
      mqtt.loop();
    }
  }
}
