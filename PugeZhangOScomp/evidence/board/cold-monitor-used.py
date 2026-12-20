import os,termios,select,time,datetime,json,signal
from pathlib import Path
root=Path('/home/zpg/Work/PugeZhangOScomp/evidence/board');root.mkdir(exist_ok=True)
meta=Path('/tmp/pgos-cold-monitor.json')
now=datetime.datetime.now(datetime.timezone.utc)
log=root/('cold-boot-'+now.strftime('%Y%m%dT%H%M%SZ')+'.log')
state={'pid':os.getpid(),'log':str(log),'state':'waiting-for-power','started_utc':now.isoformat(),'host_transmitted_bytes':0,'saw_spl':False,'saw_card_kernel_load':False,'purpose':'Read-only cold boot capture. No menu selection or autoboot interruption.'}
def save():meta.write_text(json.dumps(state,indent=2)+'\n')
running=True
def stop(*_):
 global running
 running=False
signal.signal(signal.SIGTERM,stop);signal.signal(signal.SIGINT,stop)
fd=os.open('/dev/ttyUSB0',os.O_RDONLY|os.O_NOCTTY|os.O_NONBLOCK)
a=termios.tcgetattr(fd);a[0]=0;a[1]=0;a[2]=termios.CS8|termios.CREAD|termios.CLOCAL;a[3]=0;a[4]=termios.B115200;a[5]=termios.B115200;a[6][termios.VMIN]=0;a[6][termios.VTIME]=0
termios.tcsetattr(fd,termios.TCSANOW,a)
save();window=b'';deadline=time.monotonic()+24*3600
try:
 with log.open('ab',buffering=0) as out:
  while running and time.monotonic()<deadline:
   if not select.select([fd],[],[],1)[0]:continue
   data=os.read(fd,65536)
   if not data:continue
   out.write(data)
   for value in data:
    window=(window+bytes([value]))[-100:];changed=False
    if window.endswith(b'U-Boot SPL '):state.update(state='spl',saw_spl=True);changed=True
    if window.endswith(b'Retrieving file: /pgos/kernel-vf2.bin'):state.update(state='loading-card-kernel',saw_card_kernel_load=True);changed=True
    if window.endswith(b'pgos$ '):state.update(state='pgos-shell',shell_seen_utc=datetime.datetime.now(datetime.timezone.utc).isoformat());changed=True
    if window.endswith(b'starfive login: '):state['state']='linux-login-prompt';changed=True
    if changed:save()
except Exception as error:
 state.update(state='error',error=str(error));raise
finally:
 os.close(fd)
 state['monitor_stopped']=True;save()
