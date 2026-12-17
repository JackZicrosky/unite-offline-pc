# ablate.sh <out file> <skip list>...: for every list of left-out plays, two fair 4v4 matches of equal base brains, strategy on one side (51, then 52)
cd "$(dirname "$0")/.."; O=$1; shift; : > $O
for s in "$@"; do for c in 51 52; do timeout 700 bash tools/duel.sh master master UN_AI_PLAYS=1 UN_AI_ONLY=$c UN_AI_IDLE=1 UN_AI_SKIP=$s > probe/one.txt 2>&1
python - "$c" "$s" >> $O <<'P'
import re,sys; c,s=sys.argv[1:]; t=open('probe/one.txt',encoding='utf8',errors='replace').read(); m=re.findall(r'\[match\] (\d+:30) score (\d+)-(\d+) levels (\d+)-(\d+) lost (\d+)-(\d+)',t); w=re.search(r'winner camp (\d+)',t); g=1 if c=='51' else -1
print(f'skip {s:12} side {c}', 'WON ' if w and w[1]==c else 'lost' if w else 'no result', ' | '.join(f'{a} points {g*(int(x)-int(y)):+d} KOs {g*(int(q)-int(p)):+d}' for a,x,y,_,_,p,q in m), flush=True)
P
done; done; python tools/close.py
