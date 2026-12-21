# AGENTS.md

Receiver for a WL69BN LoRa weather station (Fine Offset) → local Home Assistant
via an ESP8266 + RFM9x publishing to MQTT. See `README.md` for the PHY params
and the byte-level payload map.

## Layout

- `decoder/wl69_decoder.py` — reference payload decoder; `python3 decoder/wl69_decoder.py` runs the self-test.
- `firmware/esp8266/wl69_mqtt_8266/` — production firmware (LoRa → decode → MQTT + HA discovery).
- `firmware/esp8266/wl69_rx_8266/` — ESP8266 bring-up receiver.
- `firmware/feather_m0/` — Feather M0 receiver and PHY scanner.
- `firmware/esp32/` — ESP32 PHY scanner.
- Firmware is grouped by board; each sketch folder name must match its `.ino` name.
- `homeassistant/` — HA YAML (rain utility meters, template sensor, Lovelace card).
- `docs/blog-post.html` — project write-up.
- `reference/` — vendor firmware dump, gitignored; never commit.

## Conventions

- The decoder in Python and the decode in `wl69_mqtt_8266.ino` must stay in sync; change both, and keep the self-test samples passing.
- Never commit secrets. `arduino_secrets.h` is gitignored; edit only the `.example`.
- Firmware is built with arduino-cli (ESP8266 core; libs: LoRa by Sandeep Mistry, PubSubClient). There is no ESPHome config — the `sx127x` component doesn't receive on ESP8266.
- Keep HA entity IDs stable (`sensor.wl69_weather_station_*`); `homeassistant/` depends on them.
- Ask before adding CSS, examples, or instructional/doc files.
- Run `git fetch` and make sure the branch is current before starting work.

## Hardware & flashing

- Production: ESP8266 (ESP8266EX), typically `/dev/cu.usbserial-0001`.
  - `arduino-cli compile --fqbn esp8266:esp8266:nodemcuv2 firmware/esp8266/wl69_mqtt_8266`
  - `arduino-cli upload -p <port> --fqbn esp8266:esp8266:nodemcuv2 firmware/esp8266/wl69_mqtt_8266`
- MQTT broker `10.58.82.15:1883`, Wi-Fi SSID `smarthome` — both in `wl69_mqtt_8266.ino` (not secret; creds live in `arduino_secrets.h`). PubSubClient `failed rc=-2` on connect means the broker is unreachable at that IP:port (check Mosquitto), not a firmware bug.
- Feather M0 scanner (SAMD21), `firmware/feather_m0/wl69_scan`, typically `/dev/cu.usbmodem1101`, `--fqbn adafruit:samd:adafruit_feather_m0`.
- Port names drift across reconnects. `arduino-cli board list` shows ESP boards as "Unknown"; identify the chip with the esptool binary (`esptool ... flash-id` prints e.g. ESP8266EX vs ESP32) before flashing so you don't push an ESP8266 sketch to an ESP32.
- ESP8266 serial: the boot banner is 74880 baud (garbles at 115200); app logs read clean at 115200 after it. `LoRa OK, listening.` confirms the radio init.

## Related devices (reference, not this repo's unit)

WeatherXM **Gen 1 = WS1300** is a *different* device from this repo's WG1200/WL69
(`0x00003096`, header `1B 41 69`, fixed 915.0 MHz). Open-source firmware:
`WeatherXM/ws1300-firmware` (`docs/lora-protocol-v12-wg0.6.2.md`).

- Same modem as the WG1200 (SF7 / BW125 / CR4-5 / sync 0x12 / preamble 8) but a **serial-derived channel**: `channel = serial_last_byte % 8`; `freq = region_base + 100 kHz + channel*200 kHz`. US (base 915) → 915.1–916.5 MHz, 200 kHz spacing.
- Frame: `model_id = 0x01` @byte 0; `packet_type` @byte 3 (01 BOOT / 02 ADV / 03 SENSORS / 04 GNSS); `station_id` = bytes 4–7 = first 4 bytes of the serial.
- It camps on its one channel forever and transmits sparsely — to find one, lock the radio to its single channel; a hopping sweep misses it.
