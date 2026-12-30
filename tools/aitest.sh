# aitest.sh [ENV=..]: start the silent test game (test save), wait for the title, log in
cd "$(dirname "$0")/.."; python tools/close.py; rm -rf v1.17.2/run/dumpai; mkdir v1.17.2/run/dumpai
(python tools/launch_test.py ${SECS:-3000} UN_GLOG=1 UN_NETLOG=1 UN_TEXT=TestBot "$@" > probe/launch.log 2>&1 &)
: > server/work/game.log.mark 2>/dev/null; sleep 5; for i in $(seq 60); do sleep 2; grep -q "did not open" probe/launch.log && break; tasklist | grep -q unite.exe && grep -aq "Local account 1 logged in" server/work/game.log && break; done; sleep 12; date "+%I:%M %p"; cat probe/launch.log
