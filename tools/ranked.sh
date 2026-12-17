# ranked.sh: fresh test game -> ranked match until the fight begins
cd "$(dirname "$0")/.."; bash tools/aitest.sh "$@" > probe/ai.log 2>&1
bash tools/live.sh do "press A 0.3" 15 "press B 0.2" 3 "press B 0.2" 3 "press B 0.2" 2 "press A 0.2" 6 "press L 0.2" 3; bash tools/step.sh 0.1 >/dev/null; cp v1.17.2/run/last.png v1.17.2/run/a.png
bash tools/live.sh do "press A 0.2" 6 "press A 0.2" 9
L() { tr -d '\033' < server/work/game.log | grep -c "$1"; }      # the queue takes 10 to 90 s: confirm when the server asks, then pick
for i in $(seq 70); do [ $(L 'humans confirm until') -gt 0 ] && break; sleep 2; done; sleep 2
for i in 1 2 3 4; do bash tools/live.sh do "press A 0.2" 3; [ $(L 'confirms hero') -gt 0 ] && break; done
for i in $(seq 45); do [ $(L 'begins the fight') -gt 0 ] && break; [ $(L 'locks hero') -gt 0 ] || bash tools/live.sh do "press A 0.2"; sleep 3; done
[ $(L 'begins the fight') -gt 0 ] && echo "fight began" || echo "NO MATCH"; date '+%I:%M:%S %p'
