"""close the Unite window cleanly (only a window owned by this project's unite.exe), then wait for the launcher to finish"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import ctypes as C,time,re,subprocess,sys
from ctypes import wintypes as W
# the player's own game runs under the launcher: never close that one
if re.search(rb'Pok[^\r\n]{1,3}mon Unite\.exe',subprocess.run(['tasklist'],capture_output=True).stdout): sys.exit('the player is playing (launcher open): nothing closed')
u=C.windll.user32; k=C.windll.kernel32; found=[]
@C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
def cb(h,_):
    b=C.create_unicode_buffer(64); u.GetClassNameW(h,b,64)
    if b.value=='TotKRecomp':
        p=W.DWORD(); u.GetWindowThreadProcessId(h,C.byref(p)); H=k.OpenProcess(0x1000|0x100000,0,p.value); n=C.create_unicode_buffer(400); s=W.DWORD(400); k.QueryFullProcessImageNameW(W.HANDLE(H),0,n,C.byref(s))
        if n.value.replace('\\','/').lower().startswith(_P.R.lower()): found.append((h,H))
    return True
u.EnumWindows(cb,0)
for h,H in found: u.PostMessageW(W.HWND(h),0x10,0,0); print('closed' if k.WaitForSingleObject(W.HANDLE(H),30000)==0 else 'still running')
if not found: print('no window')
time.sleep(6)
