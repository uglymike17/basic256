#!/bin/sh
# Run the benchmarks several times with no windows and report the median time
# of every case, checking that each run printed the same checksums.
#
#   run_bench.sh <path-to-basic256> [runs] [baseline.csv]
#
# Same as run_bench.ps1: the programs are TestSuite/Benchmark/benchmark.kbs and
# callbench.kbs; a case is a line ". name - Nms", a checksum a line
# "checksum name = value". The medians are written as CSV to bench_results.csv
# in the current folder (override with BENCH_CSV) so a later run can name it as
# the baseline. Exits 1 if the checksums differ between runs or from the
# baseline.
#
# On Linux with no display, set QT_QPA_PLATFORM=offscreen.

set -eu

exe=$1
runs=${2:-5}
baseline=${3:-}
csv=${BENCH_CSV:-bench_results.csv}

case $exe in
	/*) ;;
	*) exe=$(pwd)/$exe ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
benchdir=$(cd "$here/../../TestSuite/Benchmark" && pwd)
programs=${BENCH_PROGRAMS:-"benchmark.kbs callbench.kbs"}

raw=$(mktemp)
trap 'rm -f "$raw"' EXIT

run=1
while [ "$run" -le "$runs" ]; do
	for prog in $programs; do
		out=$(cd "$benchdir" && "$exe" -s "$prog" 2>&1 || true)
		cases=$(printf '%s\n' "$out" | grep -c '^\. .* - -\{0,1\}[0-9]*ms' || true)
		if [ "$cases" -eq 0 ]; then
			echo "run $run, $prog: no results"
			printf '%s\n' "$out" | head -10
			exit 1
		fi
		echo "run $run, $prog: $cases cases"
		printf '%s\n' "$out" | tr -d '\r' >> "$raw"
	done
	run=$((run + 1))
done

# times and checksums in the order the cases first appear
awk -v baseline="$baseline" -v csv="$csv" '
	BEGIN {
		if (baseline != "") {
			while ((getline line < baseline) > 0) {
				if (line ~ /^"case"/) continue
				# "case","median","runs","checksum"
				n = split(line, f, /","/)
				gsub(/^"/, "", f[1]); gsub(/"$/, "", f[n])
				bmed[f[1]] = f[2]; bsum[f[1]] = f[4]; hasb[f[1]] = 1
			}
		}
	}
	/^\. .* - -?[0-9]+ms/ {
		line = $0
		sub(/^\. /, "", line)
		ms = line; sub(/^.* - /, "", ms); sub(/ms.*$/, "", ms)
		name = line; sub(/ - -?[0-9]+ms.*$/, "", name)
		if (!(name in count)) { order[++ncases] = name }
		count[name]++
		t[name, count[name]] = ms + 0
		next
	}
	/^checksum [^ ]+ = / {
		name = $2
		v = $0; sub(/^checksum [^ ]+ = /, "", v); sub(/[ \t]+$/, "", v)
		if (!(name in sum)) sum[name] = v
		else if (sum[name] != v) { bad[name] = 1 }
		next
	}
	END {
		failed = 0
		print "\"case\",\"median\",\"runs\",\"checksum\"" > csv
		printf "%-44s %8s %10s %8s %6s  %s\n", "case", "median", "baseline", "speedup", "match", "checksum"
		for (i = 1; i <= ncases; i++) {
			name = order[i]; n = count[name]
			for (a = 1; a <= n; a++) s[a] = t[name, a]
			for (a = 2; a <= n; a++) { v = s[a]; b = a - 1; while (b > 0 && s[b] > v) { s[b + 1] = s[b]; b-- } s[b + 1] = v }
			if (n % 2) med = s[(n + 1) / 2]; else med = int((s[n / 2] + s[n / 2 + 1]) / 2 + 0.5)
			runs = ""
			for (a = 1; a <= n; a++) runs = runs (a > 1 ? " " : "") t[name, a]
			cs = (name in sum) ? sum[name] : ""
			if (name in bad) { print "CHECKSUM DIFFERS BETWEEN RUNS: " name; failed = 1 }
			bm = ""; sp = ""; m = ""
			if (name in hasb) {
				bm = bmed[name]
				if (med > 0) sp = sprintf("%.2fx", bm / med)
				if (bsum[name] != cs) { m = "NO"; failed = 1 } else m = (cs != "" ? "yes" : "-")
			}
			printf "%-44s %8d %10s %8s %6s  %s\n", name, med, bm, sp, m, cs
			printf "\"%s\",\"%d\",\"%s\",\"%s\"\n", name, med, runs, cs > csv
		}
		print "medians written to " csv
		if (failed) { print "FAILED: checksums do not match"; exit 1 }
	}
' "$raw"
