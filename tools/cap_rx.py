import serial, time, re
s=serial.Serial("/dev/cu.usbmodem1301", 9600, timeout=0.2)
# probe for a console: send newline, help, ?
for probe in (b"\r\n", b"help\r\n", b"?\r\n"):
    s.write(probe); s.flush(); time.sleep(0.3)
buf=bytearray(); t0=time.time()
while time.time()-t0<22:
    c=s.read(1024)
    if c: buf+=c
s.close()
open("/private/tmp/claude-501/-Users-odisharkins/459b15cf-7e07-4cfe-a449-ea364b327521/scratchpad/rx.log","wb").write(buf)
txt=buf.decode("latin-1")
# strip ANSI color codes
txt=re.sub(r'\x1b\[[0-9;]*m','',txt)
lines=[re.sub(r' +',' ',x).strip() for x in re.split(r'[\r\n]+',txt)]
# Keep lines of interest
import collections
seen=collections.Counter()
interesting=[]
for l in lines:
    if not l: continue
    low=l.lower()
    if any(k in low for k in ("mqtt","broker","thingsboard","tb:","host","://","token","temp","humi","wind","rain","rssi","ws_","pubkey"," sn","telemetry","submit","payload","{")):
        interesting.append(l)
for l in interesting:
    print(l)
print("\n==== total bytes:", len(buf))
