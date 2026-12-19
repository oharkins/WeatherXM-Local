# WeatherXM-Local — WL69 LoRa weather station → local Home Assistant

Reverse-engineering and receiving a **WL69BN** LoRa weather station
(FCC ID `WA5WL69BN`, Fine-Offset family; SHT30 temp/RH + LTR390 UV/light +
wind + rain) with an **independent ESP8266/ESP32 + RFM9x receiver**, so the data
goes straight to a **local Home Assistant** (via ESPHome) instead of the
vendor's Seeed gateway + ThingsBoard cloud.

Status: **receiving, decoded, and validated end-to-end.** ESPHome config ready to
flash; humidity high-byte is the one open decode item.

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
[0:2] 1B 41       frame header (fixed)
[2]   69          sensor type
[3:7] 00 00 30 96 device id
[8]   counter     +1 per transmit
[14:15] u16_be    temp °F = raw/160     (°C = raw/288 − 17.78)
[16]  byte        humidity low byte of (RH*10)   *
[17]  byte        wind speed
[18]  byte        wind gust
[19]  byte        wind direction °        **
[20:22] u16_be    light (lux)
[22]  byte        UV index = raw/10
[23:25] u16_be    rain, cumulative bucket count   ***
```
\* humidity: byte[16] is the LOW byte of (RH×10) — exact below 25.5 %, wraps above
(27.6 %→20, 28.0 %→24). The high bits are **not** a standalone cleartext byte
(diffed MSB=0 vs MSB=1 packets, none found) — bit-packed or in the encrypted
tail. Reliable only <25.5 % until located.
\** wind dir validated 153–187°; one byte can't hold >255° — re-verify W/N.
\*** rain = 2-byte big-endian **CONFIRMED** by crossing 255 (byte[23] 00→01 at
count 256; 0x011B=283, console 284). mm-per-tip conversion unknown.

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

## Status & open items

Receiving and decoding end-to-end (WL69 → ESP8266 + RFM9x → `wl69_decoder` →
structured values). ESPHome config ready to flash.

Open:
- **Humidity MSB** — exact below 25.5% RH; the high bit above that isn't located
  in cleartext (bit-packed or in the AES tail).
- **Rain mm-per-tip** and **wind-speed unit** — raw counts are correct, just need
  the vendor scale factors to label units.

The ESPHome `sx127x` component is built into ESPHome core (PR #7490) — the config
needs a recent ESPHome. If `sx127x` is unknown, update ESPHome or pull it with
`external_components: [{ source: github://pr#7490, components: [sx127x] }]`.
