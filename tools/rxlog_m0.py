import serial, time, sys
port="/dev/cu.usbmodem1101"
for _ in range(40):
    try: s=serial.Serial(port,115200,timeout=0.5); break
    except Exception: time.sleep(0.5)
else: print("no port"); sys.exit(1)
log=open("/private/tmp/claude-501/-Users-odisharkins/459b15cf-7e07-4cfe-a449-ea364b327521/scratchpad/scan_m0.log","w")
t0=time.time()
while time.time()-t0<1800:
    line=s.readline().decode("latin-1","replace").rstrip()
    if line: log.write(line+"\n"); log.flush()
s.close(); log.close()
