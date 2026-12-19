# WeatherXM-Local — WL69 LoRa weather station → local Home Assistant

Reverse-engineering and receiving a **WL69BN** LoRa weather station
(FCC ID `WA5WL69BN`, Fine-Offset family; SHT30 temp/RH + LTR390 UV/light +
wind + rain) with an **independent ESP8266/ESP32 + RFM9x receiver**, so the data
goes straight to a **local Home Assistant** (via ESPHome) instead of the
vendor's Seeed gateway + ThingsBoard cloud.

Status: **fully decoded and live in Home Assistant** via a direct arduino-LoRa →
MQTT bridge (ESP8266 + RFM9x). Every field is authoritative — the layout was
confirmed against WeatherXM's open-source gateway firmware.

## LoRa PHY (how to receive it)

| param | value |
|---|---|
| frequency | 915 MHz (US) |
| spreading factor | SF7 |
| bandwidth | 125 kHz |
| coding rate | 4/5 |
| sync word | 0x12 (SX127x "private") |
| CRC | on |
| header | explicit, preamble 8 |

Device_ID `0x00003096`, SensorType `0x69`. Transmits a 43-byte packet ~every 20 s.

## Payload decode

Bytes 25–42 are an AES block / MIC and are ignored — all telemetry is in the
clear in bytes 0–24. See `decoder/wl69_decoder.py` (`python3 wl69_decoder.py`
runs a self-test against captured samples).

```
[0:2]  1B 41        frame header          [2] 69 sensor type   [3:7] device id
[7:9]  counter       [9] tx power(&0x3F)   [11] battery = byte × 20 mV
temperature °F = ((pl[14]<<8|pl[15]) >> 4) / 10   (signed 12-bit)
humidity   %RH = ((pl[15]<<8|pl[16]) & 0x03FF) / 10         ← high 2 bits in pl[15]!
wind speed m/s = (((pl[15]&0x08)<<5) | pl[17]) / 10         (/2 if fw<0x40)
wind gust  m/s = (((pl[15]&0x04)<<6) | pl[18]) / 10
wind dir   deg = pl[19] | ((pl[20]&0x80)<<1)                (9-bit)
illuminance lx = ((pl[20]&0x7F)<<8 | pl[21]) × 10
solar     W/m² = lux × 0.007892   (= lux / 126.7)
uv index       = pl[22] × 0.1
rain mm        = (pl[23]<<8 | pl[24]) × 0.254   (0.254 mm/tick)
tail [25:42]   = network signature (NOT encrypted data)
```
Field layout confirmed against WeatherXM's open-source gateway firmware
([wg1200-firmware](https://github.com/WeatherXM/wg1200-firmware), `ws_1001` =
"FineOffset WL69"). Several fields are **bit-packed** and share bytes — notably
**byte[15]** carries temperature's low nibble, humidity's high 2 bits, and the
9th bits of wind speed/gust. Mistaking it for a plain "temp low byte" is what
made humidity look undecodable; it was in the clear all along. The 18-byte tail
is a **network signature**, not encryption (the firmware's `ws_1001` keys are
zero stubs and decryption is disabled in the open edition).

Decode was validated by pairing over-the-air packets (byte[8]) against the
sensor's own FTDI debug console (`PacketCnt`) at 9600 baud — the console is the
ground-truth Rosetta Stone.

## Layout

- `esphome/` — **`wl69-weather.yaml`**: the production target. ESPHome config for
  ESP8266 + RFM9x that receives, decodes on-board, and exposes native Home
  Assistant sensors (temp, humidity, wind, light, UV, rain, RSSI) over the
  ESPHome API — no MQTT bridge needed. Uses the `sx127x` external component for
  raw LoRa RX. `secrets.yaml.example` shows the WiFi secrets to supply.
- `decoder/` — `wl69_decoder.py`, the reusable payload decoder + self-test
  (`python3 wl69_decoder.py`). The reference implementation of the byte map.
- `firmware/` — Arduino sketches (build/flash with arduino-cli):
  - `wl69_rx_8266/` — **ESP8266 + RFM9x locked receiver (SF7/BW125).** The proven
    bare-metal receiver; end-to-end validated (LoRa → decode → JSON).
  - `wl69_rx/` — Feather M0 RFM95 locked receiver (also works; radio onboard).
  - `wl69_scan/`, `wl69_scan_esp32/` — promiscuous scanners that sweep SF×BW to
    find an unknown sensor's PHY.
  - `rfm_probe*/`, `rfm_autodetect/`, `rfm_perm_8266/` — SPI wiring diagnostics
    (read RegVersion 0x42, expect 0x12; pin-permutation and float/short tests).
- `captures/` — raw packet + console logs used to derive and validate the decode.
- `tools/` — one-off serial sniff / dual-port correlation scripts.
- `reference/` — vendor Seeed ESP32-S3 gateway flash dump (`low2m.bin`) used to
  extract the LoRa PHY params. **Vendor firmware — gitignored, not committed.**

## Hardware

- **Production receiver:** ESP8266 (NodeMCU) + Adafruit RFM9x breakout. ESP8266
  pins: HSPI SCK=14 / MISO=12 / MOSI=13, CS=15, RST=16, DIO0=5, EN→3V3.
- **Also works:** Adafruit Feather M0 RFM95 (radio soldered onboard; CS=8 RST=4
  DIO0=3). Handy because the integrated radio removes wiring variables.
- **Sensor console (ground truth):** WL69 FTDI @ 9600 baud.
- **Debugging lesson:** a long "radio silent" saga across three MCUs turned out
  to be **flaky breadboard + jumper wires**, not the radio or soldering. Fresh
  breadboard/wires fixed it instantly. Floating-MISO / 0x00↔0xFF / "no shared
  ground" symptoms across multiple MCUs → suspect the breadboard/wires first.

## Status

Receiving, fully decoded, and live in Home Assistant
(WL69 → ESP8266 + RFM9x → `firmware/wl69_mqtt_8266` → MQTT → HA). All fields are
authoritative per the WeatherXM WG1200 source: temperature, humidity (full range),
wind speed/gust (m/s), direction, illuminance, solar W/m², UV, rain (mm), battery,
RSSI. Nothing open on the decode.

Notes:
- The ESPHome variant (`esphome/wl69-weather.yaml`) is kept for reference but the
  `sx127x` component's packet interrupt doesn't fire on ESP8266 — the arduino-LoRa
  MQTT bridge is the working path. ESP32 may work with ESPHome if you prefer it.
- `firmware/wl69_mqtt_8266/arduino_secrets.h` (WiFi/MQTT creds) is gitignored;
  copy the `.example` to set yours.
