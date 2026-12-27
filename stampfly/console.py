"""Print the Stamp Fly's USB console with timestamps.  console.py <port> <seconds>"""
import serial, sys, time
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 115200; s.timeout = .2; s.dtr = False; s.rts = False
end = time.time() + float(sys.argv[2])
start = time.time()
while time.time() < end:
    try:
        if not s.is_open: s.open()
        line = s.readline().decode(errors="replace").rstrip()
        if line: print(f"{time.time() - start:6.1f} {line[:200]}", flush=True)
    except (OSError, serial.SerialException):
        s.close(); time.sleep(.2)
