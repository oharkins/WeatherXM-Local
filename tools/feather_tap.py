import serial, time
for _ in range(20):
    try: s=serial.Serial("/dev/cu.usbmodem1101",115200,timeout=0.3); break
    except Exception: time.sleep(0.5)
f=open("feather_stream.log","a")
t0=time.time()
while time.time()-t0<1800:
    try: line=s.readline().decode("latin-1","replace").rstrip()
    except: continue
    if line.startswith("t="):
        stamp=time.strftime("%H:%M:%S")
        f.write(f"{stamp} {line}\n"); f.flush()
s.close(); f.close()
