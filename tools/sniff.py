import serial, time, sys

port = "/dev/cu.usbserial-A5069RR4"
rates = [9600, 2400, 1200, 19200, 4800, 38400, 57600, 115200]
LISTEN = 4.0

for baud in rates:
    try:
        s = serial.Serial(port, baud, timeout=0.3)
    except Exception as e:
        print(f"[{baud}] open error: {e}"); continue
    buf = bytearray()
    t0 = time.time()
    while time.time() - t0 < LISTEN:
        chunk = s.read(512)
        if chunk:
            buf += chunk
    s.close()
    n = len(buf)
    printable = sum(1 for b in buf if 32 <= b < 127 or b in (9,10,13))
    ratio = (printable/n) if n else 0
    print(f"[{baud}] bytes={n} printable={ratio:.0%}")
    if n:
        # show raw hex head and ascii
        head = buf[:120]
        print("   hex:", head.hex(" "))
        asc = "".join(chr(b) if 32<=b<127 else "." for b in head)
        print("   asc:", asc)
    sys.stdout.flush()
