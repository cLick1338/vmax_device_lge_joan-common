#!/bin/bash
# Vmax: run kbench on the connected joan and save results under $KBENCH_RESULTS (default ~/android/kbench-results)
# usage: run.sh <label> [-r reps] [-l little_khz] [-b big_khz] [-t "tests"] [-p]
set -eo pipefail
here=$(dirname "$(realpath "$0")")
label=${1:?usage: run.sh <label> [-r reps] [-l little_khz] [-b big_khz] [-t "tests"] [-p]}; shift
reps=7 lf=1555200 bf=1958400 perf=0
tests="syscall yield pipe futex hackbench pagefault mmap open stat fork pipebw"
while getopts "r:l:b:t:p" o; do
	case $o in r) reps=$OPTARG ;; l) lf=$OPTARG ;; b) bf=$OPTARG ;; t) tests=$OPTARG ;; p) perf=1 ;; *) exit 2 ;; esac
done

ADB=${ADB:-adb.exe}
adb() { (cd /mnt/c && "$ADB" "$@"); }
winpath() { if [[ $ADB == *.exe ]]; then wslpath -w "$1"; else echo "$1"; fi; }

[ "$here/kbench" -nt "$here/kbench.c" ] || "$here/build.sh" >/dev/null

out=${KBENCH_RESULTS:-$HOME/android/kbench-results}/$(date +%Y%m%d-%H%M%S)-$label
mkdir -p "$out"

adb root >/dev/null; adb wait-for-device
adb push "$(winpath "$here/kbench")" /data/local/tmp/kbench >/dev/null
adb push "$(winpath "$here/kbench-device.sh")" /data/local/tmp/kbench-device.sh >/dev/null
adb shell chmod 755 /data/local/tmp/kbench /data/local/tmp/kbench-device.sh

{
	echo "label: $label"
	echo "date: $(date -Iseconds)"
	echo "reps: $reps little_khz: $lf big_khz: $bf perf: $perf"
	echo "kbench: $(git -C "$here" rev-parse --short HEAD 2>/dev/null)$(git -C "$here" diff --quiet -- . 2>/dev/null || echo -dirty)"
	adb shell 'cat /proc/version; echo "build: $(getprop ro.build.version.incremental) $(getprop ro.build.date)"; echo "uptime: $(cut -d" " -f1 /proc/uptime)"'
} | tr -d '\r' > "$out/meta.txt"
cat "$out/meta.txt"
echo "running $reps reps of: $tests (keep the device idle)"

adb shell sh /data/local/tmp/kbench-device.sh "$reps" "$lf" "$bf" "'$tests'" "$perf" | tr -d '\r' | tee "$out/raw.txt" |
	awk -F, '$1=="R"{n++; printf "\r%d results", n} END{print ""}'

grep '^M,' "$out/raw.txt" | cut -d, -f2- >> "$out/meta.txt"
{ echo "rep,cluster,test,ns_per_op"; grep '^R,' "$out/raw.txt" | cut -d, -f2-; } > "$out/results.csv"
{ echo "rep,cpu0_khz,cpu4_khz,max_tsens"; grep '^F,' "$out/raw.txt" | cut -d, -f2-; } > "$out/freq.csv"
[ $perf = 1 ] && { echo "cluster,test,event,count,ops"; grep '^P,' "$out/raw.txt" | cut -d, -f2-; } > "$out/perf.csv"
grep -q '^M,restored' "$out/raw.txt" || echo "WARNING: device state restore not confirmed; check governors/core_ctl" >&2
awk -F, -v lf=$lf -v bf=$bf 'NR>1 && ($2!=lf || $3!=bf){print "WARNING: clocks off target in rep " $1 ": " $2 "/" $3 " kHz (throttled?)"}' "$out/freq.csv" >&2
echo "saved $out"
