#!/usr/bin/env python3
"""
WL69BN LoRa weather-station decoder (authoritative).

Decodes the 43-byte LoRa payload broadcast by a WL69BN weather station
(FCC ID WA5WL69BN; Fine-Offset WL69 family). The field layout and scaling below
are taken directly from WeatherXM's open-source gateway firmware
(github.com/WeatherXM/wg1200-firmware, main/ws/supported/ws_1001/ws_1001_decoders.cpp
— whose own comment calls it "FineOffset WL69 weather station packets").

Key insight that unlocked full humidity: several fields are BIT-PACKED and share
bytes. In particular byte[15] carries temperature's low nibble, humidity's high
2 bits, and the 9th bits of wind speed/gust. Treating byte[15] as "temp low byte"
is what made humidity undecodable earlier — it isn't a standalone byte.

The trailing 18 bytes (25..42) are a NETWORK SIGNATURE, not encrypted data — all
telemetry is in the clear. (The ws_1001 crypto keys in the vendor firmware are
zero stubs and decryption returns false in the open edition.)

------------------------------------------------------------------------------
LoRa PHY to receive it (SX127x / RFM95):
    915 MHz · SF7 · BW 125 kHz · CR 4/5 · sync 0x12 · CRC on · explicit header · preamble 8
------------------------------------------------------------------------------
Field map (pl = payload bytes; fw = pl[1]; wind divisor = 2 if fw<0x40 else 10):

  [0:2]  1B 41            frame header
  [2]    69               sensor type
  [3:7]  u32 BE           device id (0x00003096)
  [7:9]  u16 BE           packet counter
  [9]    byte & 0x3F      tx power (fw>=0x40)
  [11]   byte * 20        battery, millivolts   (0xFF = n/a)
  temperature degF = ( ((pl[14]<<8|pl[15]) >> 4) )/10, signed 12-bit   (0x07FF err)
  humidity   %RH  = ( (pl[15]<<8|pl[16]) & 0x03FF ) / 10               (0x03FF err)
  wind speed m/s  = ( ((pl[15]&0x08)<<5) | pl[17] ) / wind_div         (0x01FF err)
  wind gust  m/s  = ( ((pl[15]&0x04)<<6) | pl[18] ) / wind_div         (0x01FF err)
  wind dir   deg  = pl[19] | ((pl[20]&0x80)<<1), 9-bit                 (0x01FF err)
  illuminance lux = ( (pl[20]&0x7F)<<8 | pl[21] ) * 10                 (0x7FFF err)
  solar  W/m2     = lux * 0.007892   ( = lux / 126.7 )
  uv index        = pl[22] * 0.1
  rain mm         = (pl[23]<<8 | pl[24]) * 0.254   (0.254 mm/tick = 0.01 in)
------------------------------------------------------------------------------
"""

WL69_HEADER    = 0x1B   # byte[1] is the firmware version, not a constant
WL69_TYPE      = 0x69
WL69_DEVICE_ID = 0x00003096

PHY = {
    "freq_hz": 915_000_000, "spreading_factor": 7, "bandwidth_hz": 125_000,
    "coding_rate_denom": 5, "sync_word": 0x12, "crc": True, "preamble": 8,
}


def _u16(b, i):
    return (b[i] << 8) | b[i + 1]


def decode(payload):
    """Decode a WL69 payload (bytes / list[int] / hex string). Returns a dict;
    fields reading their error sentinel come back as None. `valid` is True when
    header/type/device-id match this sensor."""
    if isinstance(payload, str):
        payload = bytes.fromhex(payload.replace(" ", ""))
    b = list(payload)
    if len(b) < 25:
        raise ValueError(f"payload too short: {len(b)} bytes (need >= 25)")

    device_id = (b[3] << 24) | (b[4] << 16) | (b[5] << 8) | b[6]
    valid = b[0] == WL69_HEADER and b[2] == WL69_TYPE and device_id == WL69_DEVICE_ID

    fw = b[1]
    wdiv = 2.0 if fw < 0x40 else 10.0

    traw = (_u16(b, 14) >> 4)
    if traw == 0x07FF:
        temp_f = None
    elif traw & 0x0800:                       # signed 12-bit
        temp_f = ((traw | 0xF000) - 0x10000) / 10.0
    else:
        temp_f = traw / 10.0

    hraw = _u16(b, 15) & 0x03FF
    humidity = None if hraw == 0x03FF else round(hraw / 10.0, 1)

    wsraw = ((b[15] & 0x08) << 5) | b[17]
    wind_speed = None if wsraw == 0x01FF else round(wsraw / wdiv, 1)
    wgraw = ((b[15] & 0x04) << 6) | b[18]
    wind_gust = None if wgraw == 0x01FF else round(wgraw / wdiv, 1)

    wdir = b[19] | ((b[20] & 0x80) << 1)
    wind_dir = None if wdir == 0x01FF else wdir

    iraw = ((b[20] & 0x7F) << 8) | b[21]
    lux = None if iraw == 0x7FFF else iraw * 10
    solar = None if lux is None else round(lux * 0.007892, 2)

    return {
        "valid": valid,
        "device_id": f"0x{device_id:08X}",
        "counter": _u16(b, 7),
        "temp_f": None if temp_f is None else round(temp_f, 1),
        "temp_c": None if temp_f is None else round((temp_f - 32) * 5 / 9, 1),
        "humidity_pct": humidity,
        "wind_speed_ms": wind_speed,
        "wind_gust_ms": wind_gust,
        "wind_dir_deg": wind_dir,
        "lux": lux,
        "solar_wm2": solar,
        "uv_index": round(b[22] * 0.1, 1),
        "rain_mm": round(_u16(b, 23) * 0.254, 2),
        "battery_mv": None if b[11] == 0xFF else b[11] * 20,
    }


# (hex payload, expected subset) — real captures spanning the humidity range
SAMPLES = [
    ("1B 41 69 00 00 30 96 00 06 14 89 8E 02 02 2A D3 A4 00 00 14 00 0A 00 00 00",
     {"temp_f": 68.5, "humidity_pct": 93.2}),                       # MSB=3 (huff)
    ("1B 41 69 00 00 30 96 00 01 14 39 8F 02 02 2D D3 00 00 00 00 00 01 00 00 00",
     {"temp_f": 73.3, "humidity_pct": 76.8}),                       # boundary
    ("1B 41 69 00 00 30 96 00 49 14 39 96 02 18 2A 30 C4 00 2D 9D 00 01 00 01 1B",
     {"temp_f": 67.5, "humidity_pct": 19.6, "wind_gust_ms": 4.5,
      "wind_dir_deg": 157, "rain_mm": 71.88}),                      # MSB=0 + rain 283 ticks
]


def _selftest():
    ok = True
    for hexp, expect in SAMPLES:
        got = decode(hexp)
        for k, v in expect.items():
            if got[k] != v:
                ok = False
                print(f"  MISMATCH {k}: got {got[k]} expected {v}")
        print(f"cnt={got['counter']:>3} T={got['temp_f']}F RH={got['humidity_pct']}% "
              f"wind={got['wind_speed_ms']}/{got['wind_gust_ms']}m/s@{got['wind_dir_deg']} "
              f"lux={got['lux']} solar={got['solar_wm2']} uv={got['uv_index']} "
              f"rain={got['rain_mm']}mm batt={got['battery_mv']}mV valid={got['valid']}")
    print("SELFTEST", "PASS" if ok else "FAIL")


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1:
        import json
        print(json.dumps(decode(" ".join(sys.argv[1:])), indent=2))
    else:
        _selftest()
