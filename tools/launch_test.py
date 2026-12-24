"""launch_test.py <seconds> [ENV=value ..]: the test save's database, the server and a silent off-screen game, started directly. Never touches the player's own save."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import subprocess,os,sys,time,shutil,socket
D=_P.R+''; G=D+'v1.17.2/'; R=G+'run/'; S=D+'server/'; B=next((a[18:] for a in sys.argv if a.startswith('UNITE_TEST_SERVER=')),S+'src/src/SpiritUnite.Core/bin/Release/net10.0/')
def up(p):
    with socket.socket() as s: s.settimeout(.3); return s.connect_ex(('127.0.0.1',p))==0
assert not up(33071) and not up(10002),'a database or server is already running (the player may be playing): nothing started'
# The player's own log (out.txt from a launcher run) is kept before a test writes over it: logs/play-<time>.txt, the newest 10
def keep_play_log():
    o=R+'out.txt'; m=R+'logs/.last-test'
    if not os.path.exists(o): return
    st=os.stat(o); sig=f'{st.st_size} {int(st.st_mtime)}'
    if os.path.exists(m) and open(m).read().strip()==sig: return
    os.makedirs(R+'logs',exist_ok=True); shutil.copy2(o,R+'logs/play-'+time.strftime('%Y%m%d-%H%M%S',time.localtime(st.st_mtime))+'.txt')
    old=sorted(f for f in os.listdir(R+'logs') if f.startswith('play-'))
    for f in old[:-10]: os.remove(R+'logs/'+f)
keep_play_log()
open(R+'ctl.txt','w').close(); shutil.rmtree(R+'shots',ignore_errors=True); os.makedirs(R+'shots'); open(R+'err.txt','w').close()
for d in('userdata-test','overlay','crashes','cache'): os.makedirs(R+d,exist_ok=True)
W=lambda p:p.replace('/','\\')
env=dict(os.environ,TOTK_CTL=R+'ctl.txt',TOTK_PC_SHOT_DIR=R+'shots',TOTK_PRESS_CLOCK='wall',TOTK_PRESS='B@450',UNITE_SETTINGS=W(R+'settings-test.ini'),NXR_SETTINGS=W(R+'settings-test.ini'),UN_AI_KNOWLEDGE=W(D+'ai-knowledge.txt'),UNITE_META=W(D+'ai-meta.txt'),UN_AI_MEMORY=W(R+'ai-memory-test.txt'),
 TOTK_IMG=W(G+'img'),TOTK_ROMFS=W(R+'romfs-none'),TOTK_ROMFS_PACK=W(G+'romfs.bin'),TOTK_USERDATA=W(R+'userdata-test'),TOTK_OVERLAY=W(R+'overlay'),TOTK_CRASH_DIR=W(R+'crashes'),TOTK_DLSS_FG='0',TOTK_FSR_FG='0',TOTK_PAUSE_UNFOCUSED='0',TOTK_RENDER_RES='1920x1080',TOTK_RES_SCALE='auto',
 TOTK_AUDIO='null',TOTK_NO_FOCUS='1',UN_OFFSCREEN='1',NX_SET_DISPLAY_WINDOW_MODE='windowed',DOTNET_ROOT=S+'dotnet',DOTNET_CLI_TELEMETRY_OPTOUT='1',DOTNET_MULTILEVEL_LOOKUP='0')
env.pop('VULKAN_SDK',None); env.update(a.split('=',1) for a in sys.argv[2:])
if env.get('UNITE_SAVE')=='new': env['TOTK_USERDATA']=W(R+'userdata-new-test'); os.makedirs(R+'userdata-new-test',exist_ok=True)   # the save that starts from nothing (test copy)
def run(cmd,log,cwd,low=0x20 if 'UNITE_TEST_PRIO=normal' in sys.argv else 0x4000): return subprocess.Popen(cmd,cwd=cwd,env=env,stdout=open(log,'wb'),stderr=subprocess.STDOUT,stdin=subprocess.DEVNULL,creationflags=0x08000000|low)
def wait(p,port,n):
    for _ in range(n*5):
        if up(port): return
        if p.poll() is not None: break
        time.sleep(.2)
    raise SystemExit(f'port {port} did not open')
db=srv=g=None; t=time.time()
try:
    db=run([S+'mariadb/bin/mariadbd.exe','--defaults-file='+S+'work/'+('my-new-test.ini' if env.get('UNITE_SAVE')=='new' else 'my-test.ini'),'--console'],S+'work/db.log',S); wait(db,33071,60)
    srv=run([S+'dotnet/dotnet.exe',B+'SpiritUnite.Core.dll'],S+'work/game.log',B); wait(srv,10002,90)
    g=run([G+'rt/unite.exe',W(G+'img')],R+'out.txt',R)
    try: print('game ended, code',g.wait(int(sys.argv[1])),f'after {time.time()-t:.0f}s')
    except subprocess.TimeoutExpired: print('stopped by the time limit')
finally:
    for p in(g,srv): 
        if p and p.poll() is None: p.kill(); p.wait()
    try:
        os.makedirs(R+'logs',exist_ok=True); st=os.stat(R+'out.txt'); open(R+'logs/.last-test','w').write(f'{st.st_size} {int(st.st_mtime)}')
    except OSError: pass
    if db and db.poll() is None:
        import ctypes; k=ctypes.windll.kernel32; e=k.OpenEventW(2,False,f'MySQLShutdown{db.pid}')
        if e: k.SetEvent(e)
        try: db.wait(15)
        except subprocess.TimeoutExpired: db.kill()
