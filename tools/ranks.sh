# ranks.sh <out file> "<allies> <opponents>"...: one fair 4v4 match for each pair, as shipped
cd "$(dirname "$0")/.."; O=$1; shift; : > $O
for p in "$@"; do timeout 700 bash tools/duel.sh $p UN_AI_IDLE=1 $EXTRA > probe/one.txt 2>&1
python - "$p" >> $O <<'P'
import re,sys; a,b=sys.argv[1].split(); t=open('probe/one.txt',encoding='utf8',errors='replace').read(); m=re.findall(r'\[match\] 9:30 score (\d+)-(\d+) levels \S+ lost (\d+)-(\d+)',t); w=re.search(r'winner camp (\d+)',t)
print(f'{a} (51) vs {b} (52): winner', (a+' 51' if w[1]=='51' else b+' 52') if w else 'no result', m, flush=True)
P
done; python tools/close.py
