"""List every file in the Bulbagarden Archives' Pokemon UNITE categories with its size and URL (archives_index.json)."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import json, sys, time, urllib.request, urllib.parse
A = 'https://archives.bulbagarden.net/w/api.php'; UA = {'User-Agent': 'unite-offline-preservation/1.0'}
def q(**p):
    p.update(format='json'); r = urllib.request.urlopen(urllib.request.Request(A + '?' + urllib.parse.urlencode(p), headers=UA), timeout=60)
    return json.load(r)
cats = [c['*'] for c in q(action='query', list='allcategories', acprefix='Pokémon UNITE', aclimit=200, acprop='size')['query']['allcategories'] if c.get('files')]
out = {}
for cat in cats:
    cont = {}
    while True:
        d = q(action='query', generator='categorymembers', gcmtitle='Category:' + cat, gcmtype='file', gcmlimit=500, prop='imageinfo', iiprop='size|url|mime', **cont)
        for p in d.get('query', {}).get('pages', {}).values():
            ii = (p.get('imageinfo') or [{}])[0]
            if ii.get('url'): out[p['title']] = dict(cat=cat, w=ii['width'], h=ii['height'], url=ii['url'], mime=ii.get('mime'), bytes=ii.get('size'))
        if 'continue' not in d: break
        cont = {k: v for k, v in d['continue'].items()}; time.sleep(0.5)
    print(cat, len(out), flush=True); time.sleep(0.5)
json.dump(out, open(sys.argv[1], 'w', encoding='utf8'), indent=0)
