import serial, time
port="/dev/cu.usbserial-A5069RR4"
log=open("/private/tmp/claude-501/-Users-odisharkins/459b15cf-7e07-4cfe-a449-ea364b327521/scratchpad/boot.log","wb")
s=serial.Serial(port, 9600, timeout=0.05)
# hold DTR/RTS deasserted so a physical replug is a clean boot
s.setDTR(False); s.setRTS(False)
triggers=[b'\r',b' ',b'c',b'+',b'm',b'?',b'\n']
t0=time.time(); i=0; saw_boot=False; boot_t=None
while time.time()-t0<75:
    # continuously tickle the console
    s.write(triggers[i%len(triggers)]); i+=1
    c=s.read(256)
    if c:
        log.write(c); log.flush()
        if not saw_boot and (b'RFM95' in c or b'calibration' in c or b'System Run' in c or b'Ver' in c):
            saw_boot=True; boot_t=time.time()
    # after boot detected, keep flooding hard for 8s to hold cal mode
    time.sleep(0.03)
s.close(); log.close()
