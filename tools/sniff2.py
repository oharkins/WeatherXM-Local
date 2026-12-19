import serial, time, re, sys
ports=["/dev/cu.usbmodem1301","/dev/cu.usbserial-110"]
rates=[115200, 9600, 230400, 57600]
for port in ports:
    print(f"\n########## {port} ##########")
    for baud in rates:
        try:
            s=serial.Serial(port, baud, timeout=0.2)
        except Exception as e:
            print(f"[{baud}] open error: {e}"); continue
        buf=bytearray(); t0=time.time()
        while time.time()-t0<3.0:
            c=s.read(512)
            if c: buf+=c
        s.close()
        n=len(buf); pr=sum(1 for b in buf if 32<=b<127 or b in(9,10,13))
        print(f"[{baud}] bytes={n} printable={(pr/n if n else 0):.0%}")
        if n and pr/n>0.7:
            txt=buf.decode("latin-1")
            for l in [re.sub(r' +',' ',x).strip() for x in re.split(r'[\r\n]+',txt)]:
                if l: print("   |", l)
            break
        elif n:
            print("   hex:", buf[:80].hex(" "))
    sys.stdout.flush()
