#!/system/bin/sh
# Vmax: on-device kbench runner; pins clocks, runs every test per cluster, restores state on exit
# args: reps little_khz big_khz "tests" perf(0|1)
B=/data/local/tmp/kbench
REPS=$1 LF=$2 BF=$3 TESTS=$4 PERF=$5
C=/sys/devices/system/cpu
P0=$C/cpufreq/policy0 P4=$C/cpufreq/policy4 CC=$C/cpu4/core_ctl/min_cpus

g0=$(cat $P0/scaling_governor) x0=$(cat $P0/scaling_max_freq)
g4=$(cat $P4/scaling_governor) x4=$(cat $P4/scaling_max_freq)
cc=$(cat $CC 2>/dev/null)
echo "M,saved,policy0=$g0/$x0 policy4=$g4/$x4 core_ctl_min=$cc"

restore() {
	trap - EXIT INT TERM HUP
	echo $x0 > $P0/scaling_max_freq; echo $g0 > $P0/scaling_governor
	echo $x4 > $P4/scaling_max_freq; echo $g4 > $P4/scaling_governor
	[ -n "$cc" ] && echo $cc > $CC
	echo kbench > /sys/power/wake_unlock
	echo "M,restored,policy0=$(cat $P0/scaling_governor)/$(cat $P0/scaling_max_freq) policy4=$(cat $P4/scaling_governor)/$(cat $P4/scaling_max_freq) core_ctl_min=$(cat $CC 2>/dev/null)"
}
trap restore EXIT
trap 'exit 1' INT TERM HUP

echo kbench > /sys/power/wake_lock
[ -n "$cc" ] && echo 4 > $CC
echo $LF > $P0/scaling_max_freq; echo performance > $P0/scaling_governor
echo $BF > $P4/scaling_max_freq; echo performance > $P4/scaling_governor
sleep 2

maxtemp() {
	m=0
	for z in /sys/class/thermal/thermal_zone*; do
		case $(cat $z/type) in tsens_tz_sensor*) t=$(cat $z/temp); [ "$t" -gt "$m" ] && m=$t ;; esac
	done
	echo $m
}

# little = cpu0 / cpus0-3, big = cpu4 / cpus4-7; hackbench gets the whole cluster
mask() { case $1:$2 in little:hackbench) echo 0f ;; big:hackbench) echo f0 ;; little:*) echo 01 ;; big:*) echo 10 ;; esac; }

for r in $(seq 1 $REPS); do
	echo "F,$r,$(cat $C/cpu0/cpufreq/scaling_cur_freq),$(cat $C/cpu4/cpufreq/scaling_cur_freq),$(maxtemp)"
	for t in $TESTS; do
		for cl in little big; do
			set -- $(taskset $(mask $cl $t) $B $t)
			echo "R,$r,$cl,$t,$2"
		done
	done
done

if [ "$PERF" = 1 ]; then
	for t in $TESTS; do
		for cl in little big; do
			simpleperf stat --csv -e cpu-cycles:k,instructions:k -o /data/local/tmp/kbench.perf \
				taskset $(mask $cl $t) $B $t > /data/local/tmp/kbench.out 2>/dev/null
			ops=$(grep "^$t " /data/local/tmp/kbench.out | cut -d' ' -f3)
			grep -E '^[0-9]+,(cpu-cycles|instructions):[ku],' /data/local/tmp/kbench.perf |
				while IFS=, read cnt ev rest; do echo "P,$cl,$t,$ev,$cnt,$ops"; done
		done
	done
	rm -f /data/local/tmp/kbench.perf /data/local/tmp/kbench.out
fi
echo "F,end,$(cat $C/cpu0/cpufreq/scaling_cur_freq),$(cat $C/cpu4/cpufreq/scaling_cur_freq),$(maxtemp)"
