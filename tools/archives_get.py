"""Download the files listed by archives_list.py (one at a time, skipping models/manga and ones already here)."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import json, os, sys, time, urllib.request, hashlib
idx = json.load(open(sys.argv[1], encoding='utf8')); out = sys.argv[2]; UA = {'User-Agent': 'unite-offline-preservation/1.0'}
todo = [(t, v) for t, v in idx.items() if 'models' not in v['cat'] and 'Manga' not in v['cat']]
for n, (t, v) in enumerate(todo):
    ext = os.path.splitext(v['url'])[1].lower()
    if ext not in ('.png', '.jpg', '.jpeg', '.webp', '.gif'): continue
    f = os.path.join(out, hashlib.md5(t.encode()).hexdigest()[:16] + ext)
    if os.path.exists(f): continue
    for k in range(3):
        try:
            data = urllib.request.urlopen(urllib.request.Request(v['url'], headers=UA), timeout=120).read(); open(f, 'wb').write(data); break
        except Exception as e:
            print('retry', t.encode('ascii', 'replace').decode(), e, flush=True); time.sleep(5)
    if n % 100 == 0: print(n, len(todo), time.strftime('%I:%M %p'), flush=True)
    time.sleep(0.25)
print('done', time.strftime('%I:%M %p'))
