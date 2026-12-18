# Run the benchmarks several times with no windows and report the median time
# of every case, checking that each run printed the same checksums.
#
#   run_bench.ps1 <path-to-basic256.exe> [-Runs 5] [-Csv out.csv] [-Baseline base.csv]
#
# The programs are TestSuite/Benchmark/benchmark.kbs and callbench.kbs, or the
# ones given with -Programs. A case is a line ". name - Nms"; a checksum is a
# line "checksum name = value" (only callbench.kbs prints them).
#
# -Csv writes the medians and checksums so a later run can be compared against
# them with -Baseline, which adds the speedup and a checksum match column.
# The script exits 1 if the checksums differ between runs or from the
# baseline: a faster build that computes something else is a failure.
#
# Qt's bin folder must be on PATH (or set QT_DIR): a build that cannot find
# its DLLs exits at once with no output, which would look like an empty run.

param(
	[Parameter(Mandatory = $true, Position = 0)][string]$Exe,
	[int]$Runs = 5,
	[string[]]$Programs,
	[string]$Csv,
	[string]$Baseline
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Programs) {
	$Programs = @(
		(Join-Path $root 'TestSuite/Benchmark/benchmark.kbs'),
		(Join-Path $root 'TestSuite/Benchmark/callbench.kbs')
	)
}
if ($env:QT_DIR -and (Test-Path (Join-Path $env:QT_DIR 'bin'))) {
	$env:PATH = (Join-Path $env:QT_DIR 'bin') + ';' + $env:PATH
}
$Exe = (Resolve-Path $Exe).Path

$times = [ordered]@{}		# case -> list of ms
$sums = [ordered]@{}		# case -> list of checksums
$failed = $false

for ($run = 1; $run -le $Runs; $run++) {
	foreach ($prog in $Programs) {
		$dir = Split-Path -Parent (Resolve-Path $prog).Path
		Push-Location $dir
		try {
			$out = & $Exe -s (Split-Path -Leaf $prog) 2>&1 | ForEach-Object { "$_" }
		} finally {
			Pop-Location
		}
		$cases = 0
		foreach ($line in $out) {
			if ($line -match '^\. (.+) - (-?\d+)ms\s*$') {
				$name = $Matches[1]
				if (-not $times.Contains($name)) { $times[$name] = New-Object System.Collections.Generic.List[int] }
				$times[$name].Add([int]$Matches[2])
				$cases++
			} elseif ($line -match '^checksum (\S+) = (.*?)\s*$') {
				$name = $Matches[1]
				if (-not $sums.Contains($name)) { $sums[$name] = New-Object System.Collections.Generic.List[string] }
				$sums[$name].Add($Matches[2])
			}
		}
		if ($cases -eq 0) {
			Write-Host "run $run, $(Split-Path -Leaf $prog): no results - is Qt on PATH?"
			$out | Select-Object -First 10 | ForEach-Object { Write-Host "  $_" }
			exit 1
		}
		Write-Host "run $run, $(Split-Path -Leaf $prog): $cases cases"
	}
}

function Get-Median([int[]]$v) {
	$s = $v | Sort-Object
	$n = $s.Count
	if ($n % 2) { return $s[($n - 1) / 2] }
	return [math]::Round(($s[$n / 2 - 1] + $s[$n / 2]) / 2)
}

$base = @{}
if ($Baseline) {
	Import-Csv $Baseline | ForEach-Object { $base[$_.case] = $_ }
}

$rows = foreach ($name in $times.Keys) {
	$checksum = ''
	if ($sums.Contains($name)) {
		$distinct = @($sums[$name] | Select-Object -Unique)
		if ($distinct.Count -ne 1) {
			Write-Host "CHECKSUM DIFFERS BETWEEN RUNS: $name -> $($distinct -join ', ')"
			$failed = $true
		}
		$checksum = $distinct[0]
	}
	$row = [ordered]@{
		case     = $name
		median   = Get-Median $times[$name].ToArray()
		runs     = ($times[$name] -join ' ')
		checksum = $checksum
	}
	if ($Baseline) {
		$b = $base[$name]
		if ($b) {
			$row.baseline = $b.median
			$row.speedup = if ([int]$row.median -gt 0) { '{0:N2}x' -f ([double]$b.median / [double]$row.median) } else { '' }
			if ($b.checksum -ne $checksum) {
				$row.match = 'NO'
				$failed = $true
			} else {
				$row.match = if ($checksum) { 'yes' } else { '-' }
			}
		}
	}
	[pscustomobject]$row
}

$rows | Format-Table -AutoSize | Out-String -Width 200 | Write-Host
if ($Csv) {
	$rows | Select-Object case, median, runs, checksum | Export-Csv -NoTypeInformation -Path $Csv
	Write-Host "medians written to $Csv"
}
if ($failed) {
	Write-Host 'FAILED: checksums do not match'
	exit 1
}
exit 0
