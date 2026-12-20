import os,sys,termios,select,time,datetime,tty
original_stdin=termios.tcgetattr(sys.stdin.fileno())
tty.setraw(sys.stdin.fileno())
from pathlib import Path
path=Path('/home/zpg/Work/PugeZhangOScomp/evidence/board')
path.mkdir(exist_ok=True)
log=path/('serial-'+datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ')+'.log')
fd=os.open('/dev/ttyUSB0',os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
a=termios.tcgetattr(fd)
a[0]=0;a[1]=0;a[2]=termios.CS8|termios.CREAD|termios.CLOCAL;a[3]=0
a[4]=termios.B115200;a[5]=termios.B115200
a[6][termios.VMIN]=0;a[6][termios.VTIME]=0
termios.tcsetattr(fd,termios.TCSANOW,a)
print('Serial ready, 115200 8N1, no flow control. Log:',log,flush=True)
def count_autoboot_prompts(buffer, data):
    count = 0
    for value in data:
        buffer = (buffer + bytes([value]))[-80:]
        if buffer.endswith(b'Hit any key to stop autoboot:'):
            count += 1
    return buffer, count

buffer=b'';deadline=time.monotonic()+3600
with log.open('ab',buffering=0) as out:
 while time.monotonic()<deadline:
  readable,_,_=select.select([fd,sys.stdin],[],[],1)
  if fd in readable:
   data=os.read(fd,65536)
   if data:
    out.write(data);sys.stdout.buffer.write(data);sys.stdout.buffer.flush()
    buffer, prompts = count_autoboot_prompts(buffer, data)
    for _ in range(prompts if os.environ.get('PGOS_STOP_AUTOBOOT', '1') == '1' else 0):
     os.write(fd,b' ')
     print('\n[host] Sent space to stop U-Boot autoboot.',flush=True)
  if sys.stdin in readable:
   data=os.read(sys.stdin.fileno(),4096)
   if data:
    if data == b"\x04":break
    for value in data:
     os.write(fd,bytes([value]));time.sleep(0.003)
   else:break
os.close(fd)
termios.tcsetattr(sys.stdin.fileno(),termios.TCSANOW,original_stdin)
