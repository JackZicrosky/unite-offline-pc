"""Build Pokemon UNITE 1.17.2 for Windows from your own dump. Each step can be repeated; finished work is kept.
usage: py setup.py <step> [...]      steps, in order:
  sources                                        fetch the two public projects at the tested versions and apply the patches
  unpack <base.nsp> <update.nsp> <prod.keys>     your own dump: the game (v0) and its 1.17.2 update
  translate [jobs]                               ARM code -> C++ -> objects (hours; needs about 60 GB of free space)
  engine                                         the PC engine with the game linked in
  server                                         .NET SDK + MariaDB (downloaded from their makers, checked), tables from your dump, the server
  launcher                                       "Pokemon Unite.exe"
"""
import sys, os, subprocess, shutil, hashlib, urllib.request, json, secrets, time, zipfile
H = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/') + '/'; sys.path.insert(0, H + 'tools'); import paths as P
WEEPING = ('https://github.com/daniel-madrid-07/weeping-of-the-empire.git', '8c61da913b8a0d905f365d7766c970eee37628c1'); SPIRIT = ('https://github.com/revvmp/SpiritUNITE.git', '8544481e574e403a9fa004f0d85bc8daa8f4ef98')
NET = 'https://builds.dotnet.microsoft.com/dotnet/Sdk/10.0.405/dotnet-sdk-10.0.405-win-x64.zip'; DB = 'https://downloads.mariadb.org/rest-api/mariadb/11.8.10/mariadb-11.8.10-winx64.zip'
G = H + 'v1.17.2/'; I = G + 'img/'; SV = H + 'server/'
def run(*a, cwd=H, **k): print('>', ' '.join(str(x) for x in a)[:150], flush=True); subprocess.run([str(x) for x in a], cwd=cwd, check=True, **k)
def py(t, *a, cwd=H): run(sys.executable, H + 'tools/' + t + '.py', *a, cwd=cwd)
def fetch(url, commit, to):
    if not os.path.exists(to + '.git'): run('git', 'clone', '--no-checkout', url, to)
    run('git', '-c', 'core.autocrlf=false', 'checkout', '-q', commit, cwd=to)
def overlay(src, dst):      # upstream files beside ours; ours stay
    for d, ds, fs in os.walk(src):
        if '.git' in ds: ds.remove('.git')
        o = dst + os.path.relpath(d, src).replace('\\', '/') + '/'; os.makedirs(o, exist_ok=True)
        for f in fs:
            b = open(os.path.join(d, f), 'rb').read(); text = f.endswith(('.c', '.h', '.cpp', '.hpp', '.cs', '.inc', '.sql', '.proto', '.py')); open(o + f, 'wb').write(b.replace(b'\r\n', b'\n') if text else b)
def patch(p, into): run('git', 'apply', '--directory', into, '--whitespace=nowarn', H + 'patches/' + p)
def get(url, to, sha, algo):
    if not os.path.exists(to): print('downloading', url, flush=True); os.makedirs(os.path.dirname(to), exist_ok=True); urllib.request.urlretrieve(url, to + '.part'); os.replace(to + '.part', to)
    h = hashlib.new(algo, open(to, 'rb').read()).hexdigest()
    if h != sha.lower(): os.remove(to); sys.exit('the download does not match its maker\'s checksum: ' + url)
def dlss():      # NVIDIA's headers and loader (their licence: not in a source repository), by the engine's own list with checksums
    sys.path.insert(0, P.W); s = open(P.W + 'tools/engine/build.py', encoding='utf8').read(); import re, ast
    url = re.search(r"DLSS_URL = '([^']+)'", s)[1]; files = ast.literal_eval(re.search(r'DLSS_SDK = (\{[\s\S]*?\n\})', s)[1])
    for path, want in files.items():
        to = H + 'engine/third_party/dlss/' + ('lib/' + path.split('/')[-1] if path.startswith('lib/') else path)
        if not (os.path.exists(to) and hashlib.sha256(open(to, 'rb').read()).hexdigest() == want): get(url + path, to, want, 'sha256')
def sources():
    fetch(*WEEPING, P.W); fetch(*SPIRIT, P.S); ours = {f: open(H + f, 'rb').read() for f in subprocess.run(['git', 'ls-files', 'engine', 'server'], cwd=H, capture_output=True, text=True, check=True).stdout.split('\n') if f}
    overlay(P.W + 'engine/runtime', H + 'engine/runtime/'); overlay(P.W + 'engine/third_party', H + 'engine/third_party/'); overlay(P.S, SV + 'src/')
    for f, b in ours.items(): open(H + f, 'wb').write(b)
    dlss(); patch('engine.patch', 'engine'); patch('server.patch', 'server/src'); print('sources ready')
def unpack(base, upd, keys):
    for w in ('exefs', 'romfs'): py('unpack', base, upd, keys, G, w)
    os.makedirs(I, exist_ok=True); T = P.W + 'engine/tools/recomp/'
    for m in ('main', 'sdk', 'subsdk0'):
        with open(I + m + '.nso.log', 'w') as o: run(sys.executable, T + 'nso.py', '../exefs/' + m, m, cwd=I, stdout=o)
        with open(I + m + '.funcs.log', 'w') as o: run(sys.executable, T + 'funcs.py', m, m + '.funcs.json', cwd=I, stdout=o)
    py('icon', upd, keys)
def translate(jobs='4'):
    py('gapcheck'); py('addfuncs'); 
    for m in ('main', 'sdk', 'subsdk0'): py('addfuncs2', m); py('ehscan', m)
    for m in ('main', 'sdk', 'subsdk0'): os.makedirs(G + 'gen/' + m, exist_ok=True); py('translate', m)
    py('giants'); py('hook', '--no-compile'); py('compile', jobs, 'main', 'sdk', 'subsdk0')
def engine(): py('build_engine', 'all')
def server():
    rel = json.load(urllib.request.urlopen('https://builds.dotnet.microsoft.com/dotnet/release-metadata/10.0/releases.json')); h = next(f['hash'] for x in rel['releases'] for s in x.get('sdks', [x['sdk']]) if s['version'] == '10.0.405' for f in s['files'] if f['name'] == 'dotnet-sdk-win-x64.zip')
    get(NET, SV + 'dl/dotnet.zip', h, 'sha512'); d = json.load(urllib.request.urlopen('https://downloads.mariadb.org/rest-api/mariadb/11.8.10/')); h = next(f['checksum']['sha256sum'] for r in d['release_data'].values() for f in r['files'] if f['file_name'] == 'mariadb-11.8.10-winx64.zip'); get(DB, SV + 'dl/mariadb.zip', h, 'sha256')
    if not os.path.exists(SV + 'dotnet/dotnet.exe'): zipfile.ZipFile(SV + 'dl/dotnet.zip').extractall(SV + 'dotnet')
    if not os.path.exists(SV + 'mariadb/bin'): zipfile.ZipFile(SV + 'dl/mariadb.zip').extractall(SV); os.rename(SV + 'mariadb-11.8.10-winx64', SV + 'mariadb')
    py('romfs', 'get', 'global-metadata', I); shutil.copy(I + 'Data/Managed/Metadata/global-metadata.dat', I); py('il2cpp'); py('romfs', 'get', r'Main/6e839316\.zip$', H + 'probe/x'); py('databin', H + 'probe/tables'); py('tables')
    py('remove_pokemon', 'game', H + 'probe/x/Data/StreamingAssets/Main/6e839316.zip', G + 'run/overlay'); py('remove_pokemon', 'files', G + 'romfs.bin', SV + 'work/resources/images')      # no Duraludon in this one
    core = SV + 'src/src/SpiritUnite.Core/'; os.makedirs(SV + 'work', exist_ok=True); conf = core + 'appsettings.json'
    if not os.path.exists(conf):
        pw = secrets.token_hex(16); c = json.load(open(core + 'appsettings.example.json', encoding='utf-8-sig')); c['Database']['ConnectionString'] = f'Server=127.0.0.1;Port=33071;Database=spiritunite;User ID=root;Password={pw}'
        c.setdefault('ResourceArchive', {})['Directory'] = SV + 'work/resources'
        for k in ('TcpServer', 'HttpServer'): c.setdefault(k, {})['BindAddress'] = '127.0.0.1'
        json.dump(c, open(conf, 'w', encoding='utf8'), indent=2)
        for name in ('data', 'data-new', 'data-test'):      # the player's save, a second one that starts from nothing, and a separate one for tests
            run(SV + 'mariadb/bin/mariadb-install-db.exe', '--datadir=' + SV + name, '--password=' + pw, stdout=subprocess.DEVNULL); ini = SV + 'work/' + name.replace('data', 'my') + '.ini'
            open(ini, 'w').write(f'[mysqld]\nport=33071\nbind-address=127.0.0.1\ndatadir={SV}{name}\ninnodb_buffer_pool_size=128M\nskip-name-resolve\n')
            db = subprocess.Popen([SV + 'mariadb/bin/mariadbd.exe', '--defaults-file=' + ini]); time.sleep(8)
            try: subprocess.run([SV + 'mariadb/bin/mariadb.exe', '-h127.0.0.1', '-P33071', '-uroot', '-e', 'CREATE DATABASE IF NOT EXISTS spiritunite CHARACTER SET utf8mb4; USE spiritunite; SOURCE ' + SV + 'src/sql/spiritunite.sql;'], env=dict(os.environ, MYSQL_PWD=pw), check=True)
            finally: subprocess.run([SV + 'mariadb/bin/mariadb-admin.exe', '-h127.0.0.1', '-P33071', '-uroot', 'shutdown'], env=dict(os.environ, MYSQL_PWD=pw)); db.wait(60)
    env = dict(os.environ, DOTNET_ROOT=SV + 'dotnet', DOTNET_CLI_TELEMETRY_OPTOUT='1', DOTNET_NOLOGO='1', DOTNET_CLI_HOME=SV + 'work', NUGET_PACKAGES=SV + 'nuget'); run(SV + 'dotnet/dotnet.exe', 'build', 'src/SpiritUnite.Core', '-c', 'Release', cwd=SV + 'src', env=env)
    out = core + 'bin/Release/net10.0/'; shutil.copytree(core + 'Databin/Tables', out + 'Databin/Tables', dirs_exist_ok=True); shutil.copy(conf, out)
def launcher(): run(sys.executable, H + 'launcher/build.py')
if __name__ == '__main__':
    if len(sys.argv) < 2 or sys.argv[1] not in ('sources', 'unpack', 'translate', 'engine', 'server', 'launcher'): sys.exit(__doc__)
    globals()[sys.argv[1]](*sys.argv[2:])
