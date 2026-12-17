"""Where things are. Everything can be changed in paths.ini beside README.md (weeping = .., spirit = .., llvm = .., vulkan = .., cpu = ..)."""
import os, re
R = (os.environ.get('UNITE_ROOT') or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).replace('\\', '/').rstrip('/') + '/'
_c = {}
if os.path.exists(R + 'paths.ini'):
    for l in open(R + 'paths.ini', encoding='utf8'):
        if '=' in l and l[0] != '#': k, v = l.split('=', 1); _c[k.strip()] = v.strip().replace('\\', '/')
_d = lambda k, v: _c.get(k, v).rstrip('/') + '/'
W = _d('weeping', R + 'deps/weeping-of-the-empire')          # the engine's public source
S = _d('spirit', R + 'deps/SpiritUNITE')                     # the server's public source
LLVM = _d('llvm', 'C:/Program Files/LLVM/bin')               # clang, lld, llvm-rc
VULKAN = _c.get('vulkan', os.environ.get('VULKAN_SDK', '').replace('\\', '/'))
CPU = _c.get('cpu', '-march=x86-64-v3')                      # e.g. -march=znver3 for a Ryzen 5000: a little faster, runs on that kind of CPU only
def table_key():
    """The key of the game's tables, read from the player's own unpacked game (never part of this repository)."""
    with open(R + 'v1.17.2/img/main.bin', 'rb') as f: f.seek(0x9e723e0); return f.read(16)
