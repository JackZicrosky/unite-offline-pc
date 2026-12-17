# step.sh "cmd"...: send commands, then copy a fresh picture to run/last.png
cd "$(dirname "$0")/.."; bash tools/live.sh do "$@"; F=$(bash tools/live.sh shot); cp "$F" v1.17.2/run/last.png; bash tools/live.sh log 3 | cut -c1-200; bash tools/live.sh srv 3 200
