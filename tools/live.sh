# live.sh start <secs> [NAME=VALUE...] | do "cmd" ["cmd"...] (ctl lines, or a number = wait) | shot | log [n]
cd "$(dirname "$0")/.."; R=v1.17.2/run
case $1 in
start) s=$2; shift 2; : > $R/ctl.txt; rm -rf $R/shots; mkdir -p $R/shots; rm -f $R/build/window_*.png
  bash tools/go.sh $s 4 UN_DUMP=v1.17.2/run/dump UN_NETLOG=1 UN_GLOG=1 TOTK_PRESS_CLOCK=wall TOTK_PRESS=B@450 TOTK_CTL=v1.17.2/run/ctl.txt TOTK_PC_SHOT_DIR=v1.17.2/run/shots "$@" > probe/go.log 2>&1 ;;
do) shift; for c in "$@"; do if [[ $c =~ ^[0-9.]+$ ]]; then sleep $c; else echo "$c" >> $R/ctl.txt; sleep 0.5; fi; done ;;
shot) n=s$(date +%H%M%S); echo "shot $n" >> $R/ctl.txt; sleep 1.5; ls -t $R/shots/* 2>/dev/null | head -1 ;;
log) grep -a -E '^\[(net|log|unity|unite|crash)' $R/out.txt | awk '!s[$0]++' | tail -${2:-25} | cut -c1-400 ;;
srv) sed 's/\x1b\[[0-9;]*m//g' server/work/game.log | grep -v -i -E 'token|admin|starting|Executing|Executed|Writing|reached the end|tdm/v1|config2.xml|cdn_hash' | tail -${2:-25} | cut -c1-${3:-260} ;;
esac
