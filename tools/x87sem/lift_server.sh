#!/bin/bash
# Keep one Remill container running for a semantics directory, so lift.sh uses `docker exec` instead of starting a
# container per function. Usage: tools/x87sem/lift_server.sh start|stop SEMANTICS_DIR
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; SEM=$2; TAG=$(basename "$SEM")
case "$1" in
  start) docker run -d --rm --name sa2v-lift-$TAG -v "$ROOT/build:/b" \
           -v "$ROOT/$SEM/x86.bc:/usr/local/share/remill/14/semantics/x86.bc:ro" sa2v-remill sleep infinity ;;
  stop)  docker rm -f sa2v-lift-$TAG ;;
esac
