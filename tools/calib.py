import serial, time, sys

port="/dev/cu.usbserial-A5069RR4"
s=serial.Serial(port, 9600, timeout=0.2)

def drain(sec):
    buf=bytearray(); t0=time.time()
    while time.time()-t0<sec:
        c=s.read(256)
        if c: buf+=c
    return buf

# Reset via DTR/RTS toggle (FTDI), then spam keys to catch calibration window
print("== toggling DTR/RTS to reset ==")
s.setDTR(False); s.setRTS(False); time.sleep(0.3)
s.setDTR(True); s.setRTS(True); time.sleep(0.3)
s.setDTR(False); s.setRTS(False)
s.reset_input_buffer()

# spam common trigger chars for ~6s to interrupt into calibration mode
triggers=[b'\r', b'\n', b' ', b'c', b'C', b'+', b'm', b'M', b'\x1b', b'?']
t0=time.time(); buf=bytearray(); i=0
while time.time()-t0<6:
    s.write(triggers[i%len(triggers)]); s.flush()
    i+=1
    c=s.read(128)
    if c: buf+=c
    time.sleep(0.05)
print("---- captured during spam ----")
sys.stdout.write(buf.decode("latin-1"))
print("\n---- end ----")
s.close()
