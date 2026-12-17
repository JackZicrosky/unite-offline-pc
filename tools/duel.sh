# duel.sh <allies> <opponents> [ENV..]: one fast test match, prints how it went
cd "$(dirname "$0")/.."; python tools/close.py >/dev/null; printf "ai.allies = $1\nai.opponents = $2\ntest.speed = 6\npc.welcome_done = 1\npc.f10_hint = 3\ndisplay.fps_cap = 30\naudio.volume = 0\n" > v1.17.2/run/settings-test.ini
A=$1; O=$2; shift 2; Q=$(bash tools/ranked.sh UN_AILOG=1 "$@"); case "$Q" in *"NO MATCH"*) echo "== $A vs $O: no match began"; exit 1;; esac; bash tools/live.sh do "speed 6" >/dev/null
for i in $(seq 60); do sleep 5; grep -aq '^\[match\] 9:30' v1.17.2/run/out.txt && break; done; sleep 12
echo "== $A vs $O $* $(date '+%I:%M:%S %p')"; grep -aE '^\[match\] (3|6|9):30' v1.17.2/run/out.txt; grep -a '^\[camp\]' v1.17.2/run/out.txt | tail -1
tr -d '\033' < server/work/game.log | grep -iE 'game over|settl' | tail -2 | cut -c1-220; cp v1.17.2/run/out.txt "probe/duel_${A}_${O}$(echo "$*" | tr -c "A-Z0-9a-z" _).txt"
