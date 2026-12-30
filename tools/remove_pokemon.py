"""Take Duraludon out of the game for good: the Pokemon, its holowear, licenses, trial cards, sticker, chat stamp, shop entries,
news, missions and achievements.
usage: remove_pokemon.py server                                    the server's tables (JSON); tables.py ends with this
       remove_pokemon.py game <source 6e839316.zip> <overlay>      the game's own tables, written to the port's overlay folder
       remove_pokemon.py files <romfs.bin> <pictures folder>       its models in the unpacked game (overwritten with zeros) and its downloaded menu pictures (deleted)

A reward that was a Duraludon item becomes what the game itself pays for one you already own (coins, tickets). In the tower
battles, where the computer's team had one, Cinderace takes its place. Nobody can pick it then, not even over LAN: the server
no longer knows it, and GameData.cs refuses to start with tables that still have it (RemovedPokemon.cs)."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, os, struct, json, zipfile, io, zlib, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
POKEMON, UNIT, STAND_IN = 884, 100884, 816                       # Inteleon stands in where a list of opponents needs somebody
HOLOWEAR = range(1006088400, 1006088500)
STICKER, STAMP, TOKEN = 1007003033, 210049, 1002100013        # (100 of the tokens bought its licence)
COINS, TICKETS, HOLO_TICKETS = 1000000001, 1000000002, 1002000039
TRAINER_PARTNER, OTHER_PARTNER = 595, 100004                     # setting: "past trainers' Pokemon, 5" (Raihan's); Leon's Charizard instead

def pay(res):                # what a reward is worth: the game's own exchange values
    if res in HOLOWEAR: return HOLO_TICKETS, 18
    if res == TOKEN: return TICKETS, None                        # one ticket each
    return (COINS, 10000) if res == 1002004022 else (TICKETS, 5)

# ---- the server's tables
def server(folder, names=None):
    def load(n): return json.load(open(folder + n + '.json', encoding='utf8'))
    def save(n, rows):
        p = folder + n + '.json'; old = open(p, encoding='utf8', newline='').read()      # laid out as before
        text = json.dumps(rows, ensure_ascii=False, indent=max(1, len(old[1:].lstrip('\r\n')) - len(old[1:].lstrip()))); open(p, 'w', encoding='utf8', newline='\n').write(text + ('\n' if old.endswith('\n') else ''))
    log = {}
    def drop(n, dead):
        rows = load(n); left = [r for r in rows if not dead(r)]
        if len(left) != len(rows): save(n, left); log[n] = len(rows) - len(left)
    def change(n, f):
        rows = load(n); hits = sum(1 for r in rows if f(r))
        if hits: save(n, rows); log[n] = 'changed %d' % hits
    items = {r['OutSideItemId'] for r in load('pbOutSideItem_Base') if r.get('OutSideItemType') in (6, 19, 20) and (r['ItemParam'][0] == POKEMON or r['ItemParam'][0] in HOLOWEAR)} | {TOKEN}
    gone = items | set(HOLOWEAR); shops = {r['ShopID'] for r in load('pbShop') if r['ShopResID'] in gone}
    for n, key in (('pbPokemon_Base', 'PokemonId'), ('pbPokemon_Release', 'PokemonId'), ('pbPokemon_Avatar_Base', 'PokemonId'), ('pbStarRoadPokemon', 'PokemonId'),
                   ('pbAchievementBattleCondition', 'PokemonId'), ('pbAchievement', 'PokmonID')): drop(n, lambda r: r.get(key) == POKEMON)
    for n, key in (('pbPeriodChallengeHero', 'PokemonID'), ('pbAdventureInfo', 'PokemonId')):       # the old events' mini-games
        if os.path.exists(folder + n + '.json'): drop(n, lambda r: r.get(key) == POKEMON)
    drop('pbUnit_Base', lambda r: r['UnitId'] == UNIT); drop('pbTrainerPokemon', lambda r: r['PokemonUnitId'] == UNIT)
    drop('pbOutSideItem_Base', lambda r: r['OutSideItemId'] in items); drop('pbShop', lambda r: r['ShopID'] in shops)
    drop('pbContestant_Card_Decoration', lambda r: r['DecorationID'] == STICKER)
    drop('pbSubScriptionPeriod', lambda r: r.get('GiftPasterID') in HOLOWEAR)
    drop('pbTask_Base', lambda r: any(POKEMON in v for c in r.get('FinishCondition', []) for v in c.values() if isinstance(v, list)))
    def subs(r):
        if not shops & set(r.get('SubShopItemIDs', [])): return False
        r['SubShopItemIDs'] = [0 if x in shops else x for x in r['SubShopItemIDs']]; return True
    change('pbShop', subs)
    def reward(res, *counts):
        def f(r):
            if r.get(res) not in gone: return False
            r[res], n = pay(r[res]); r.update({c: n for c in counts if n}); return True
        return f
    change('pbDrop_Static', reward('ResID', 'ResNum')); change('pbDrop_Pack', reward('ResID', 'MinDropCount', 'MaxDropCount')); change('pbBallLotteryAward', reward('AwardResID', 'AwardResNum'))
    def opponents(r):           # both teams of a Solo Challenge stage
        lists = [k for k in ('EnemyldList', 'TeamldList') if POKEMON in r.get(k, [])]; there = {x for k in ('EnemyldList', 'TeamldList') for x in r.get(k, [])}
        for k in lists: new = next(x for x in (STAND_IN, 813, 845, 724) if x not in there); there.add(new); r[k] = [new if x == POKEMON else x for x in r[k]]
        return bool(lists)
    change('pbPveChallengeStageRoute', opponents)
    def site(r):
        if POKEMON not in r['PokemonIDList']: return False
        a = [x for x in r['PokemonIDList'] if x != POKEMON]; r['PokemonIDList'] = a + [0]; return True
    change('pbStarRoadSite', site)
    def partner(r):
        if r['GlobalId'] != TRAINER_PARTNER or r['Value'] != UNIT: return False
        r['Value'] = OTHER_PARTNER; return True
    change('pbGlobal_Base', partner)
    if names and os.path.exists(names):
        n = json.load(open(names, encoding='utf8'))
        if n.get('Pokemon', {}).pop(str(POKEMON), None): open(names, 'w', encoding='utf8', newline='\n').write(json.dumps(n, ensure_ascii=False, indent=2) + '\n'); log['names'] = 1
    print('Duraludon removed from the server\'s tables:', log or 'nothing left to remove'); return log

# ---- the game's tables: rows of protobuf fields, by the field numbers of 1.17.2
def varint(n):
    n &= (1 << 64) - 1; out = bytearray()
    while True:
        b = n & 0x7f; n >>= 7; out.append(b | (0x80 if n else 0))
        if not n: return bytes(out)
def read_varint(b, i):
    n = s = 0
    while True:
        c = b[i]; i += 1; n |= (c & 0x7f) << s; s += 7
        if c < 0x80: return n, i
def parts(row):              # [field number, value, the bytes as they are]
    i = 0; out = []
    while i < len(row):
        a = i; tag, i = read_varint(row, i); w = tag & 7
        if w == 0: v, i = read_varint(row, i)
        elif w == 2: n, i = read_varint(row, i); v = row[i:i + n]; i += n
        elif w in (1, 5): v = row[i:i + (8 if w == 1 else 4)]; i += len(v)
        else: raise ValueError('wire type %d' % w)
        out.append([tag >> 3, v, row[a:i]])
    return out
def ints(b):
    out = []; i = 0
    while i < len(b): v, i = read_varint(b, i); out.append(v)
    return out
def num(f, v): return [f, v, varint(f << 3) + varint(v)]
def blob(f, v): return [f, v, varint(f << 3 | 2) + varint(len(v)) + v]
def packed(f, vals): return blob(f, b''.join(varint(x) for x in vals))

class Table:
    def __init__(s, data):
        magic, s.version, extra, count = struct.unpack_from('<3sBII', data); s.head = (magic, s.version, extra); p = 12
        index = [struct.unpack_from('<QI', data, p + 12 * k) for k in range(count)]; p += 12 * count; s.second = []
        if s.version == 2:       # further indexes: name, then value -> the keys of its rows
            n, = struct.unpack_from('<I', data, p); p += 4
            for _ in range(n):
                ln, = struct.unpack_from('<I', data, p); p += 4; name = data[p:p + ln]; p += ln; vc, = struct.unpack_from('<I', data, p); p += 4; vals = []
                for _ in range(vc):
                    v, kc = struct.unpack_from('<iI', data, p); p += 8; vals.append((v, list(struct.unpack_from('<%dQ' % kc, data, p)))); p += 8 * kc
                s.second.append((name, vals))
        body = data[p:]; at = [a for _, a in index] + [len(body)]; s.rows = [(k, body[at[i]:at[i + 1]]) for i, (k, _) in enumerate(index)]
    def bytes(s):
        out = bytearray(struct.pack('<3sBII', *s.head, len(s.rows))); off = 0
        for k, r in s.rows: out += struct.pack('<QI', k, off); off += len(r)
        if s.version == 2:
            left = {k for k, _ in s.rows}; out += struct.pack('<I', len(s.second))
            for name, vals in s.second:
                vals = [(v, [k for k in ks if k in left]) for v, ks in vals]; vals = [x for x in vals if x[1]]
                out += struct.pack('<I', len(name)) + name + struct.pack('<I', len(vals))
                for v, ks in vals: out += struct.pack('<iI%dQ' % len(ks), v, len(ks), *ks)
        return bytes(out) + b''.join(r for _, r in s.rows)

REWARDS = {'Drop_Static': (21188, (26756,)), 'Drop_Pack': (21188, (25788, 25146)), 'BallLotteryAward': (23766, (21834,))}      # table: (reward, how many)
MODEL, UNIT_ID = 24973, 22631                       # opponents of the tower battles (databin_Monster_Base_Monster)
def monsters(t):
    rows = dict(t.rows); P = {k: parts(r) for k, r in rows.items()}; model = lambda k: next((bytes(v) for f, v, _ in P[k] if f == MODEL), b'')
    old = [k for k in P if b'uraludon' in model(k)]; new = {k: 1 for k in P if b'_cinderace_TD' in model(k)}; pairs = [(a, b) for a in old for b in new if a // 100 == b // 100]
    if not old: return 0
    fields = collections.Counter(); F = lambda k: {f: raw for f, _, raw in P[k]}       # the fields that make the Pokemon (not its strength in that stage)
    for a, b in pairs: A, B = F(a), F(b); fields.update({f for f in A.keys() | B.keys() if A.get(f) != B.get(f)})
    who = {f for f, n in fields.items() if n >= len(pairs) * 0.6 and f != UNIT_ID}
    for a in old:
        b = next((y for x, y in pairs if x == a), None) or min(new, key=lambda k: (k // 10000 != a // 10000, abs(k - a))); B = F(b)
        keep = {f: raw for f, raw in F(a).items() if f not in who}; keep.update({f: B[f] for f in who if f in B}); rows[a] = b''.join(keep[f] for f in sorted(keep))
        assert b'uraludon' not in rows[a]
    t.rows = [(k, rows[k]) for k, _ in t.rows]; return len(old)

def game(src, overlay):
    import databin as D
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    def seal(plain, name):
        s = struct.pack('<I', D.nh(name.upper().encode())); z = zlib.compressobj(9, zlib.DEFLATED, -15); c = z.compress(plain) + z.flush(); p = struct.pack('<I', D.nh(c, 17)) + c
        pad = 16 - len(p) % 16; p += bytes([pad]) * pad; e = Cipher(algorithms.AES(bytes(a ^ s[i % 4] for i, a in enumerate(D.MK))), modes.CBC(bytes(16))).encryptor()
        return b'\x22\x4a\xef' + bytes([pad]) + e.update(p) + e.finalize()
    Z = zipfile.ZipFile(io.BytesIO(open(src, 'rb').read())); changed = {}; log = {}
    entry = lambda n: '%d.bytes' % D.nh(('databin_' + n).encode())
    def table(n): return Table(D.dec(changed.get(entry(n)) or Z.read(entry(n)), 'databin_' + n))
    def write(n, t, what): b = t.bytes(); changed[entry(n)] = seal(b, 'databin_' + n); assert D.dec(changed[entry(n)], 'databin_' + n) == b; log[n] = what
    def value(row, f): return next((v for g, v, _ in parts(row) if g == f), None)
    def drop(n, dead):
        t = table(n); left = [(k, r) for k, r in t.rows if not dead(k, r)]; gone = len(t.rows) - len(left)
        if gone: t.rows = left; write(n, t, gone)
    def change(n, f):
        t = table(n); rows = []; hits = 0
        for k, r in t.rows:
            p = f(k, parts(r)); hits += p is not None; rows.append((k, r if p is None else b''.join(x[2] for x in p)))
        if hits: t.rows = rows; write(n, t, 'changed %d' % hits)
    is_ = lambda f, *ids: lambda k, r: value(r, f) in ids
    item = lambda r: (ints(value(r, 28653) or b'') or [0])[0]      # ItemParam: the Pokemon or holowear a licence or trial card is for
    items = {k for k, r in table('OutSideItem_Base').rows if value(r, 21007) in (6, 19, 20) and (item(r) == POKEMON or item(r) in HOLOWEAR)} | {TOKEN}; gone = items | set(HOLOWEAR)
    text = lambda *w: lambda k, r: any(isinstance(v, bytes) and x in v for _, v, _ in parts(r) for x in w)
    name = (b'uraludon', b'pkm_name_tag_884')
    for n in ('ActivityNotify', 'Sprite', 'PokemonGender', 'PokemonKeyCode', 'Contestant_Card_Decoration', 'FashChatText', 'Model_Display', 'Pokemon_Hero', 'Pokemon_Hero_Evolution',
              'Pokemon_Avatar_Default', 'Pokemon_Avatar_Base', 'Pokemon_Base', 'AdventureInfo', 'SubScriptionPeriod'): drop(n, text(*name))
    drop('Passive_Skill', text(b'age_884_')); drop('Active_Skill_Hero', text(b'age_884_', b'_Duraludon_')); drop('Active_Skill_Monster', text(b'_TD_884_')); drop('SkillEffect_Group_Monster', text(b'_TD_884_')); drop('SkillEffect_Group_Hero', text(b'age_884_')); drop('GainScoreAction', is_(22631, UNIT)); drop('ActorTrailAction', text(b'scoreball_0884'))
    drop('Pokemon_Talent', lambda k, r: value(r, 21185) // 100 == 9100884); drop('Talent_Plan', is_(20275, UNIT)); drop('PokemonCustomAgeReplace', is_(29829, UNIT)); drop('FortifiedNormalAttack', is_(29829, UNIT))
    drop('Scene_PokemonBalance', is_(29829, UNIT)); drop('TrainerPokemon', is_(23951, UNIT)); drop('PeriodChallengeHero', is_(29861, POKEMON)); drop('AchievementBattleCondition', is_(29829, POKEMON))
    for n in ('Pokemon_Growth', 'Pokemon_MedalCondition', 'Pokemon_Release'): drop(n, lambda k, r: k == POKEMON)
    drop('Achievement', lambda k, r: value(r, 20191) == POKEMON); drop('OutSideItem_Base', lambda k, r: k in items)
    def nested(b, deep=0):
        for f, v, _ in parts(b):
            if not isinstance(v, bytes): continue
            try:
                if v and v[-1] < 128 and POKEMON in ints(v): return True
            except IndexError: pass
            try:
                if deep < 2 and len(v) > 2 and nested(v, deep + 1): return True
            except (IndexError, ValueError): pass
        return False
    drop('ActivityTask', lambda k, r: any(f == 26137 and nested(v) for f, v, _ in parts(r)))
    shops = {k for k, r in table('Shop.group.1').rows if value(r, 26316) in gone}
    for n in ('Shop.group.1', 'Shop.group.2'):
        drop(n, lambda k, r: k in shops)
        change(n, lambda k, p: [packed(f, [0 if x in shops else x for x in ints(v)]) if f == 29061 else [f, v, raw] for f, v, raw in p] if any(f == 29061 and shops & set(ints(v)) for f, v, _ in p) else None)
    drop('HotShop', lambda k, r: value(r, 21805) in shops or text(*name)(k, r))
    def reward(res, *counts):
        def f(k, p):
            if not any(a == res and v in gone for a, v, _ in p): return None
            r, n = pay(next(v for a, v, _ in p if a == res)); return [num(a, r) if a == res else num(a, n) if n and a in counts else [a, v, raw] for a, v, raw in p if a != 20414]     # (without the item's own picture)
        return f
    for n, (res, counts) in REWARDS.items(): change(n, reward(res, *counts))
    change('Activity_AllPokem', lambda k, p: [packed(f, [x for x in ints(v) if x != POKEMON]) if f == 24953 else [f, v, raw] for f, v, raw in p] if any(f == 24953 and POKEMON in ints(v) for f, v, _ in p) else None)
    change('Battle_Global_Base', lambda k, p: [num(f, OTHER_PARTNER) if f == 24878 else [f, v, raw] for f, v, raw in p] if any(f == 24878 and v == UNIT for f, v, _ in p) else None)
    t = table('Monster_Base_Monster'); n = monsters(t); n and write('Monster_Base_Monster', t, 'Cinderace instead: %d' % n)
    print('Duraludon removed from the game\'s tables:', log or 'nothing left to remove')
    if not changed: return
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w', zipfile.ZIP_STORED) as W:
        for i in Z.infolist(): z = zipfile.ZipInfo(i.filename, i.date_time); z.compress_type = i.compress_type; z.external_attr = i.external_attr; W.writestr(z, changed.get(i.filename) or Z.read(i))
    dst = os.path.join(overlay, 'Data/StreamingAssets/Main/6e839316.zip'); os.makedirs(os.path.dirname(dst), exist_ok=True); open(dst + '.new', 'wb').write(buf.getvalue()); os.replace(dst + '.new', dst); print('->', dst)

# ---- the files: the packs that hold nothing but Duraludon's models, textures, movements and effects (found by the names inside them;
# packs it shares with others, such as the sheet with every Pokemon's move icons, stay, and nothing leads to it there any more)
PACKS = '''af7b80bc b07b824f b37b8708 b47b889b b57b8a2e b67b8bc1 b77b8d54 b87b8ee7 b97b907a ba7b920d 8ace6666 daf4d487 f54a619a
99281cc1 d1128cef 9c67796c cb23f85d f70c8649'''.split()
def files(romfs, pictures):
    import re
    n = 0
    with open(romfs, 'r+b') as F:
        h = struct.unpack('<10Q', F.read(80)); table, size, data = h[7], h[8], h[9]; F.seek(table); t = F.read(size); at = 0; found = {}
        while at + 32 <= len(t):
            _, _, off, length, _, name = struct.unpack_from('<IIQQII', t, at); found[t[at + 32:at + 32 + name].decode('utf8', 'replace')] = (data + off, length); at += 32 + (name + 3 & ~3)
        for p in PACKS:
            off, length = found[p + '.bundle']; F.seek(off); b = F.read(length)
            if not any(b): continue
            if not (b.startswith(b'UnityFS') and re.search(rb'uraludon|_0884\d\d', b)): sys.exit(p + ' is not the pack this expects (another version of the game?): stopped')
            F.seek(off); F.write(bytes(length)); n += 1
    pics = [os.path.join(d, f) for d, _, fs in os.walk(pictures) for f in fs if re.search(r'Duraludon|DragonMoon_(task_)?884_', f)]
    for f in pics: os.remove(f)
    print('Duraludon\'s files: %d model packs emptied, %d pictures deleted' % (n, len(pics)))

if __name__ == '__main__':
    core = _P.R+'server/src/src/SpiritUnite.Core/Databin/'
    if sys.argv[1:2] == ['server']: server(core + 'Tables/', core + 'Names/en.json')
    elif sys.argv[1:2] == ['game'] and len(sys.argv) == 4: game(sys.argv[2], sys.argv[3])
    elif sys.argv[1:2] == ['files'] and len(sys.argv) == 4: files(sys.argv[2], sys.argv[3])
    else: sys.exit(__doc__)
