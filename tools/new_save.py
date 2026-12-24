"""new_save.py <folder> <ini>: an empty save database (a trainer who does not exist yet) in server/<folder>, with server/work/<ini> to start it.
Does nothing if the folder is already there: an existing save is never touched. e.g. new_save.py data-new my-new.ini"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import json,os,re,socket,subprocess,sys,time
SV=os.path.abspath(os.path.dirname(os.path.abspath(__file__))+'/../server').replace('\\','/')+'/'; name,inif=sys.argv[1:3]
if os.path.exists(SV+name): sys.exit('already there, left alone: '+SV+name)
pw=re.search(r'(?i)password=([^;]*)',json.load(open(SV+'src/src/SpiritUnite.Core/appsettings.json',encoding='utf-8-sig'))['Database']['ConnectionString'])[1]
with socket.socket() as s: s.settimeout(.3); assert s.connect_ex(('127.0.0.1',33071)),'a save database is running (is the game open?)'
Q=dict(stdout=subprocess.DEVNULL,stdin=subprocess.DEVNULL,creationflags=0x08000000); E=dict(os.environ,MYSQL_PWD=pw); B=SV+'mariadb/bin/'; C=['-h127.0.0.1','-P33071','-uroot']
subprocess.run([B+'mariadb-install-db.exe','--datadir='+SV+name,'--password='+pw],check=True,**Q); ini=SV+'work/'+inif
open(ini,'w').write(f'[mysqld]\nport=33071\nbind-address=127.0.0.1\ndatadir={SV}{name}\ninnodb_buffer_pool_size=128M\nskip-name-resolve\n')
db=subprocess.Popen([B+'mariadbd.exe','--defaults-file='+ini],**Q)
try:
    for _ in range(60):
        time.sleep(1)
        with socket.socket() as s:
            s.settimeout(.3)
            if not s.connect_ex(('127.0.0.1',33071)): break
    subprocess.run([B+'mariadb.exe',*C,'-e','SOURCE '+SV+'src/sql/spiritunite.sql;'],env=E,check=True,**Q)
finally: subprocess.run([B+'mariadb-admin.exe',*C,'shutdown'],env=E,**Q); db.wait(60)
print('made',SV+name)
