import serial, time
s = serial.Serial("/dev/cu.usbserial-A5069RR4", 9600, timeout=1)
t0 = time.time()
line = bytearray()
while time.time() - t0 < 15:
    b = s.read(256)
    if b:
        import sys
        sys.stdout.write(b.decode("latin-1"))
        sys.stdout.flush()
s.close()
