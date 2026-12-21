/*
 * WL69 LoRa Weather Station -> MQTT bridge (ESP8266 + Adafruit RFM9x)
 * With Home Assistant MQTT Auto-Discovery
 *
 * Uses the proven arduino-LoRa (sandeepmistry) receive path plus PubSubClient
 * to publish all decoded weather data to MQTT, with HA discovery so the
 * entities appear automatically.
 *
 * Wiring (ESP8266 / NodeMCU labels) — same as the bare-metal receiver:
 *   SCK=GPIO14(D5)  MISO=GPIO12(D6)  MOSI=GPIO13(D7)   (fixed HSPI)
 *   CS=GPIO15(D8)   RST=GPIO16(D0)   DIO0=GPIO5(D1)
 *   RFM9x EN -> 3V3,  VIN -> 3V3,  GND -> GND
 *
 * LoRa PHY (reverse-engineered, validated): 915 MHz, SF7, BW 125 kHz, CR 4/5,
 *   sync 0x12, preamble 8, explicit header, CRC on.
 *
 * MQTT topics (published, all retained):
 *   wl69/weather/temperature   °F
 *   wl69/weather/humidity      %RH
 *   wl69/weather/wind_speed    m/s
 *   wl69/weather/wind_gust     m/s
 *   wl69/weather/wind_dir      degrees
 *   wl69/weather/illuminance   lux
 *   wl69/weather/solar         W/m²
 *   wl69/weather/uv_index
 *   wl69/weather/rain          mm, cumulative station counter (never reset here)
 *   wl69/weather/battery       V
 *   wl69/weather/rssi          dBm
 *   wl69/weather/availability  online | offline  (retained, LWT; receiver only)
 *
 * Each HA entity also expires (goes unavailable) if no packet arrives for
 * STALE_AFTER_S seconds, so a dead/out-of-range station is visible in HA.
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

const char* MQTT_BROKER = "ha.local.harkinstech.com";   // hostname only, no http:// or trailing slash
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
const char* T_BATT   = BASE "battery";
const char* T_RSSI   = BASE "rssi";
const char* T_AVAIL  = BASE "availability";

// Entities go "unavailable" in HA if no state update arrives within this window
// (station transmits ~every 20 s).
#define STALE_AFTER_S 120

// Discovery payloads are ~450 bytes; leave headroom (publish() fails silently if too big).
#define MQTT_BUF_SIZE 1024

WiFiClient net;
PubSubClient mqtt(net);

unsigned long lastReconnect = 0;
const unsigned long RECONNECT_INTERVAL = 5000;

// ---- helpers ----
// State topics are retained so values reappear right after an HA restart.
void pub(const char* topic, const String& val, bool retain = true) {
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
  j += "\"exp_aft\":" + String(STALE_AFTER_S) + ",";
  if (extra.length()) j += extra + ",";
  j += "\"dev\":{\"ids\":[\"" + String(DEVICE_ID) + "\"],\"name\":\"" + String(DEVICE_NAME) +
       "\",\"mf\":\"" + String(MANUFACTURER) + "\",\"mdl\":\"" + String(MODEL) + "\"}";
  j += "}";
  if (!mqtt.publish(cfgTopic.c_str(), j.c_str(), true)) {   // retained
    Serial.print(F("Discovery publish FAILED: ")); Serial.print(objid);
    Serial.print(F(" (")); Serial.print(j.length()); Serial.println(F(" bytes)"));
  }
  mqtt.loop();
  yield();
}

void sendDiscovery() {
  haSensor("sensor", "temperature", "Temperature", T_TEMP,
           "\"unit_of_meas\":\"\\u00b0F\",\"dev_cla\":\"temperature\",\"stat_cla\":\"measurement\"");
  // Humidity: full 10-bit value (MSB = low 2 bits of pl[15]), per WG1200 source
  haSensor("sensor", "humidity", "Humidity", T_HUM,
           "\"unit_of_meas\":\"%\",\"dev_cla\":\"humidity\",\"stat_cla\":\"measurement\"");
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
  haSensor("sensor", "rain", "Rain", T_RAIN,
           "\"unit_of_meas\":\"mm\",\"dev_cla\":\"precipitation\",\"stat_cla\":\"total_increasing\"");
  haSensor("sensor", "battery", "Station Battery", T_BATT,
           "\"unit_of_meas\":\"V\",\"dev_cla\":\"voltage\",\"stat_cla\":\"measurement\",\"ent_cat\":\"diagnostic\"");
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
  if (!LoRa.begin(FREQ_HZ)) {
    Serial.println(F("LoRa init FAILED - restarting in 5 s"));
    delay(5000);
    ESP.restart();
  }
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
  net.setTimeout(2000);   // cap connect/read stalls so LoRa polling isn't starved
  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setBufferSize(MQTT_BUF_SIZE);
}

void handlePacket(int sz) {
  uint8_t d[64];
  int n = 0;
  while (LoRa.available() && n < (int)sizeof(d)) d[n++] = (uint8_t)LoRa.read();
  int rssi = LoRa.packetRssi();
  if (n < 25) return;

  // validate frame + device id. d[1] is the firmware version (not a constant), so
  // it is not filtered on; the device-id check below is what selects our station.
  if (!(d[0] == 0x1B && d[2] == 0x69)) return;
  uint32_t id = ((uint32_t)d[3] << 24) | ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 8) | d[6];
  if (id != WL69_DEVICE_ID) return;

  // --- decode per WeatherXM WG1200 ws_1001 source (FineOffset WL69) ---
  uint8_t fw = d[1];                                 // station firmware version
  float wdiv = (fw < 0x40) ? 2.0f : 10.0f;          // wind divisor by firmware version

  // temperature °F: signed 12-bit = ([14:15] >> 4), 0.1°F  (== old /160 for +temps)
  uint16_t traw = (((uint16_t)d[14] << 8) | d[15]) >> 4;
  bool temp_ok  = (traw != 0x07FF);
  float temp_f  = (traw & 0x0800) ? ((int16_t)(traw | 0xF000)) / 10.0f : traw / 10.0f;

  // humidity %RH: 10-bit = ([15:16] & 0x03FF). HIGH 2 bits live in low 2 bits of d[15].
  uint16_t hraw = (((uint16_t)d[15] << 8) | d[16]) & 0x03FF;
  bool hum_ok   = (hraw != 0x03FF);
  float humidity = hraw / 10.0f;

  // wind speed / gust m/s: 9-bit (9th bit packed into d[15])
  uint16_t wsraw = (((uint16_t)(d[15] & 0x08)) << 5) | d[17];
  bool ws_ok = (wsraw != 0x01FF);  float wspeed = wsraw / wdiv;
  uint16_t wgraw = (((uint16_t)(d[15] & 0x04)) << 6) | d[18];
  bool wg_ok = (wgraw != 0x01FF);  float wgust  = wgraw / wdiv;

  // wind direction °: 9-bit (9th bit = d[20] bit7)
  uint16_t wdir = d[19] | (((uint16_t)(d[20] & 0x80)) << 1);
  bool wdir_ok  = (wdir != 0x01FF);

  // illuminance lux: ((d[20] & 0x7F)<<8 | d[21]) * 10   (mask off wind-dir 9th bit)
  uint16_t iraw = (((uint16_t)(d[20] & 0x7F)) << 8) | d[21];
  bool lux_ok   = (iraw != 0x7FFF);
  uint32_t lux  = (uint32_t)iraw * 10;
  float   solar = (float)lux * 0.007892f;           // W/m² (= lux / 126.7)

  float uv       = d[22] * 0.1f;
  float rain_mm  = (((uint16_t)d[23] << 8) | d[24]) * 0.254f;   // 0.254 mm/tick
  uint16_t batt_mv = (uint16_t)d[11] * 20;          // battery millivolts
  bool batt_ok   = (d[11] != 0xFF);

  Serial.printf("RX T=%.1fF RH=%.1f%% wind=%.1f/%.1fm/s@%d lux=%lu solar=%.1f uv=%.1f rain=%.2fmm batt=%umV rssi=%d\n",
                temp_f, humidity, wspeed, wgust, wdir, (unsigned long)lux, solar, uv, rain_mm, batt_mv, rssi);

  if (temp_ok) pub(T_TEMP,  String(temp_f, 1));
  if (hum_ok)  pub(T_HUM,   String(humidity, 1));
  if (ws_ok)   pub(T_WSPD,  String(wspeed, 1));
  if (wg_ok)   pub(T_WGUST, String(wgust, 1));
  if (wdir_ok) pub(T_WDIR,  String(wdir));
  if (lux_ok){ pub(T_LUX,   String(lux)); pub(T_SOLAR, String(solar, 1)); }
  pub(T_UV,    String(uv, 1));
  pub(T_RAIN,  String(rain_mm, 2));
  if (batt_ok) pub(T_BATT,  String(batt_mv / 1000.0f, 2));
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
