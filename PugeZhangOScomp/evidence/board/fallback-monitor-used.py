import os,termios,select,time,datetime,json,signal
from pathlib import Path
root=Path('/home/zpg/Work/PugeZhangOScomp/evidence/board')
meta=Path('/tmp/pgos-fallback-monitor.json')
log=root/('fallback-'+datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ')+'.log')
state={'pid':os.getpid(),'log':str(log),'state':'waiting-for-reset','menu_choice_sent':False,'purpose':'Select existing Linux entry 1 on next boot only. No card configuration writes.'}
def save():meta.write_text(json.dumps(state,indent=2)+'\n')
running=True
def stop(*_):
 global running
 running=False
signal.signal(signal.SIGTERM,stop)
signal.signal(signal.SIGINT,stop)
fd=os.open('/dev/ttyUSB0',os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
a=termios.tcgetattr(fd);a[0]=0;a[1]=0;a[2]=termios.CS8|termios.CREAD|termios.CLOCAL;a[3]=0;a[4]=termios.B115200;a[5]=termios.B115200;a[6][termios.VMIN]=0;a[6][termios.VTIME]=0
termios.tcsetattr(fd,termios.TCSANOW,a)
save();window=b'';deadline=time.monotonic()+8*3600
try:
 with log.open('ab',buffering=0) as out:
  while running and time.monotonic()<deadline:
   if select.select([fd],[],[],1)[0]:
    data=os.read(fd,65536)
    if not data:continue
    out.write(data)
    for value in data:
     window=(window+bytes([value]))[-80:]
     if not state['menu_choice_sent'] and window.endswith(b'Enter choice:'):
      os.write(fd,b'1\r');state.update(menu_choice_sent=True,state='linux-entry-selected');save()
      out.write(b'\n[host] Selected original Linux menu entry 1 for this boot only.\n')
     if window.endswith(b'starfive login: '):state['state']='linux-login-prompt';save()
     if window.endswith(b'pgos$ '):state['state']='pgos-shell';save()
except Exception as error:
 state.update(state='error',error=str(error));raise
finally:
 os.close(fd)
 if state['state']!='error':state['state']='stopped'
 save()
