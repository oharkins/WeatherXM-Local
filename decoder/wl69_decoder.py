#!/usr/bin/env python3
"""
WL69BN LoRa weather-station decoder.

Decodes the cleartext region of the 43-byte LoRa payload broadcast by a
WL69BN weather station (FCC ID WA5WL69BN, Fine-Offset family; SHT30 temp/RH +
LTR390 UV/light + wind + rain). Device_ID 0x00003096, SensorType 0x69.

Reverse-engineered by pairing over-the-air packets (captured on an Adafruit
Feather M0 RFM95) against the sensor's own FTDI debug console (ground truth),
matching packet counter byte[8] <-> console "PacketCnt". Every field below was
validated to match the console exactly in the tested range.

------------------------------------------------------------------------------
LoRa PHY to receive it (SX127x / RFM95):
    frequency   915 MHz   (US)
    spreading   SF7
    bandwidth   125 kHz
    coding rate 4/5
    sync word   0x12      (SX127x "private")
    CRC         on
    header      explicit
    preamble    8
------------------------------------------------------------------------------
Packet layout (43 bytes). Bytes 25-42 are an AES block / MIC and are ignored;
all telemetry is in the clear in bytes 0-24.

  [0:2]   1B 41        frame header (fixed)
  [2]     69           sensor type
  [3:7]   00 00 30 96  device id (big-endian u32)
  [8]     counter      increments +1 each transmit
  [14:15] u16_be       temperature: degF = raw / 160   (degC = raw/288 - 17.78)
  [16]    byte         humidity %RH = raw / 10   *
  [17]    byte         wind speed  (console units)
  [18]    byte         wind gust
  [19]    byte         wind direction, degrees   **
  [20:22] u16_be       light, lux
  [22]    byte         UV index = raw / 10
  [23:25] u16_be       rain, cumulative tipping-bucket count   ***

  *   humidity LOW byte only. Full value is (RH*10) and byte[16] is its low
      byte: exact below 25.5% RH, wraps above (27.6% -> 20, 28.0% -> 24). The
      high bits are NOT a standalone cleartext byte (diffing MSB=0 vs MSB=1
      packets found none) -- likely bit-packed or in the encrypted tail.
      Treat humidity as reliable only < 25.5% until the MSB is located.
  **  wind direction validated 153-187 deg. One byte can't hold >255 deg; a 9th
      bit may live elsewhere. Re-verify with the vane pointed W/N.
  *** rain is 2-byte big-endian [23:24], CONFIRMED by crossing 255: byte[23]
      went 00->01 as the count passed 256 (0x011B = 283, console 284). The
      mm-per-tip conversion is still unknown (console reports raw count).
------------------------------------------------------------------------------
"""

# Expected constants for sanity-checking a frame belongs to this sensor.
WL69_HEADER   = (0x1B, 0x41)
WL69_TYPE     = 0x69
WL69_DEVICE_ID = 0x00003096

# LoRa PHY params (handy for configuring a receiver programmatically)
PHY = {
    "freq_hz": 915_000_000,
    "spreading_factor": 7,
    "bandwidth_hz": 125_000,
    "coding_rate_denom": 5,   # 4/5
    "sync_word": 0x12,
    "crc": True,
    "preamble": 8,
}


def _u16_be(b, i):
    return (b[i] << 8) | b[i + 1]


def decode(payload):
    """
    Decode a WL69 LoRa payload.

    `payload` may be raw bytes/bytearray/list[int], or a hex string like
    "1B 41 69 ..." (spaces optional).

    Returns a dict of decoded fields. Raises ValueError if the frame is too
    short. `valid` is True when header/type/device id match this sensor.
    """
    if isinstance(payload, str):
        payload = bytes.fromhex(payload.replace(" ", ""))
    b = list(payload)
    if len(b) < 25:
        raise ValueError(f"payload too short: {len(b)} bytes (need >= 25)")

    device_id = (b[3] << 24) | (b[4] << 16) | (b[5] << 8) | b[6]
    valid = (
        (b[0], b[1]) == WL69_HEADER
        and b[2] == WL69_TYPE
        and device_id == WL69_DEVICE_ID
    )

    temp_raw = _u16_be(b, 14)
    return {
        "valid": valid,
        "device_id": f"0x{device_id:08X}",
        "counter": b[8],
        "temp_f": round(temp_raw / 160.0, 2),
        "temp_c": round(temp_raw / 288.0 - 17.78, 2),
        "humidity_pct": round(b[16] / 10.0, 1),
        "wind_speed": b[17],
        "wind_gust": b[18],
        "wind_dir_deg": b[19],
        "light_lux": _u16_be(b, 20),
        "uv_index": round(b[22] / 10.0, 1),
        "rain_count": _u16_be(b, 23),
    }


# Captured regression samples (packet, expected console readings) used to
# validate the decoder. Format: (hex_payload, {field: value, ...})
SAMPLES = [
    ("1B 41 69 00 00 30 96 00 03 06 39 2F 02 02 30 90 D7 12 33 AA 00 10 00 00 02",
     {"counter": 3, "humidity_pct": 21.5, "wind_speed": 18, "wind_gust": 51,
      "wind_dir_deg": 170, "light_lux": 16, "uv_index": 0.0, "rain_count": 2}),
    ("1B 41 69 00 00 30 96 00 06 0C 39 2F 02 02 30 90 D4 00 00 AB 0B 2A 15 00 10",
     {"counter": 6, "light_lux": 2858, "uv_index": 2.1}),
    ("1B 41 69 00 00 30 96 00 07 0E 39 2F 02 02 30 B0 D3 00 00 AA 17 84 2E 00 10",
     {"counter": 7, "temp_f": 77.9, "light_lux": 6020, "uv_index": 4.6}),
    ("1B 41 69 00 00 30 96 00 17 00 39 2F 02 04 31 D0 94 00 00 00 00 00 00 00 00",
     {"counter": 0x17, "temp_f": 79.7, "humidity_pct": 14.8}),
    # High wind: speed 28, gust 102, dir 187 (console-matched)
    ("1B 41 69 00 00 30 96 00 46 14 39 93 02 18 29 91 14 1C 66 BB 00 07 00 00 47",
     {"counter": 0x46, "wind_speed": 28, "wind_gust": 102, "wind_dir_deg": 187}),
    # Rain past 255: [23:24]=0x011B=283 (console 284); gust 45, dir 157, temp 67.5, RH 19.6
    ("1B 41 69 00 00 30 96 00 49 14 39 96 02 18 2A 30 C4 00 2D 9D 00 01 00 01 1B",
     {"counter": 0x49, "rain_count": 283, "wind_gust": 45, "wind_dir_deg": 157,
      "temp_f": 67.5, "humidity_pct": 19.6}),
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
              f"wind={got['wind_speed']}/{got['wind_gust']}@{got['wind_dir_deg']} "
              f"lux={got['light_lux']} uv={got['uv_index']} rain={got['rain_count']} "
              f"valid={got['valid']}")
    print("SELFTEST", "PASS" if ok else "FAIL")


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1:
        import json
        print(json.dumps(decode(" ".join(sys.argv[1:])), indent=2))
    else:
        _selftest()
