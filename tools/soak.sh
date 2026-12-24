#!/bin/bash
# The per-character soak, every character and both modes side by side (tests/host/test_soak.cpp, built by host_soak.cmd).
# Usage: tools/soak.sh <fast|asan> <runs per class> <chaos fights per class> [first seed] [hp]
kind=$1; runs=$2; chaos=$3; first=${4:-1}; hp=${5:-3}
exe=./build/soak_$kind/test_soak.exe; out=build/soak_$kind; pids=""
for c in 0 1 2 3; do
    $exe runs $c $runs $first $hp > $out/runs$c.log 2>&1 & pids="$pids $!"
    $exe chaos $c $chaos $((first + c * chaos)) > $out/chaos$c.log 2>&1 & pids="$pids $!"
done
fail=0; for p in $pids; do wait $p || fail=1; done
cat $out/runs?.log $out/chaos?.log
exit $fail
