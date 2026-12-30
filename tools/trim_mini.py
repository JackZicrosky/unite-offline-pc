"""Keeps only the fields the server's records name in the mini-game tables (it refuses unknown ones). Run after tables.py."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import json, re, sys
B = _P.R+'server/src/src/SpiritUnite.Core/Databin/'
S = open(B + 'Rows/pbMiniGames.cs', encoding='utf8').read(); G = open(B + 'GameData.cs', encoding='utf8').read()
for name, args in re.findall(r'record (\w+)\((.*?)\);', S):
    keep = [a.split()[1] for a in args.split(',')]; p = B + 'Tables/' + name + '.json'
    rows = [{k: r[k] for k in keep} for r in json.load(open(p, encoding='utf8'))]
    open(p, 'w', encoding='utf8', newline='\n').write(json.dumps(rows, ensure_ascii=False, indent=1))
    key = re.findall(r'row\.(\w+)', re.search(r'LoadRecords<%s>\(row => (.*?)\);' % name, G)[1])
    ids = [tuple(r[k] for k in key) for r in rows]
    print(name, len(rows), 'DUPLICATE KEYS' if len(set(ids)) != len(ids) else 'ok')
