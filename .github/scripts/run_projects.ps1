# ─────────────────────────────────────────────────────────────────────────────
# run_projects.ps1 <path-to-basic256.exe>
#
# Runs every project fixture in TestSuite/Projects headlessly via
# `basic256 -s <project folder>` and fails the CI step if any of them does
# not behave as its expect.txt says. The PowerShell twin of run_projects.sh;
# see there for the expect.txt directives (expect-exit, expect-stderr, run,
# cwd) and for why every run starts outside the project folder.
# ─────────────────────────────────────────────────────────────────────────────
param(
    [Parameter(Mandatory = $true)]
    [string]$Basic256Exe
)

$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$projectsDir = (Resolve-Path (Join-Path $scriptDir "..\..\TestSuite\Projects")).Path
$basic256FullPath = (Resolve-Path $Basic256Exe).Path

# The raw build tree has no Qt staged next to it yet; see run_testsuite.ps1.
if ($env:QT_DIR) {
    $env:PATH = "$env:QT_DIR\bin;$env:PATH"
    $env:QT_PLUGIN_PATH = "$env:QT_DIR\plugins"
}

function Get-Directive([string[]]$lines, [string]$name) {
    foreach ($l in $lines) {
        if ($l.StartsWith("# ${name}: ")) { return $l.Substring($name.Length + 4).Trim() }
    }
    return ""
}

$tmpCwd = Join-Path ([IO.Path]::GetTempPath()) ("basic256-projects-" + [Guid]::NewGuid())
New-Item -ItemType Directory -Path $tmpCwd | Out-Null
$outFile = Join-Path ([IO.Path]::GetTempPath()) ("basic256-projects-" + [Guid]::NewGuid() + ".out")
$errFile = "$outFile.err"

$failed = $false
$count = 0
Write-Host "==> Running the project fixtures in TestSuite/Projects via: $basic256FullPath -s"
try {
    foreach ($dir in Get-ChildItem $projectsDir -Directory | Sort-Object Name) {
        $expect = Join-Path $dir.FullName "expect.txt"
        if (-not (Test-Path $expect)) { continue }
        $count++
        $lines = @(Get-Content $expect)

        $wantExit = Get-Directive $lines "expect-exit"
        if ($wantExit -eq "") { $wantExit = "0" }
        $wantErr = Get-Directive $lines "expect-stderr"
        $run = Get-Directive $lines "run"
        $target = $dir.FullName
        if ($run -ne "") { $target = Join-Path $dir.FullName $run }
        $cwd = $projectsDir
        if ((Get-Directive $lines "cwd") -eq "temp") { $cwd = $tmpCwd }

        # Start-Process with redirection, as run_testsuite.ps1 does for the
        # CompileErrors programs: & with 2>&1 would turn stderr into errors
        $p = Start-Process -FilePath $basic256FullPath -ArgumentList "-s", ('"' + $target + '"') `
            -WorkingDirectory $cwd -RedirectStandardOutput $outFile -RedirectStandardError $errFile `
            -NoNewWindow -PassThru -Wait
        $code = $p.ExitCode

        # ReadAllText, not Get-Content -Raw: that gives $null for an empty file
        $gotOut = ([IO.File]::ReadAllText($outFile)).Replace("`r", "").TrimEnd("`n")
        $gotErr = ([IO.File]::ReadAllText($errFile)).Replace("`r", "")
        $wantOut = (($lines | Where-Object { -not $_.StartsWith("# ") }) -join "`n").TrimEnd("`n")

        $problems = @()
        if ("$code" -ne $wantExit) { $problems += "exit code $code, expected $wantExit" }
        if ($wantErr -ne "" -and -not $gotErr.Contains($wantErr)) { $problems += "stderr does not contain: $wantErr" }
        if ($gotOut -cne $wantOut) { $problems += "stdout differs from expect.txt" }
        if ($wantExit -eq "0") {
            if (("$gotOut`n$gotErr") -match "(?m)\bfail\b") { $problems += "printed 'fail'" }
            if (-not $gotOut.Contains("PROJECT_TEST_PASSED")) { $problems += "no PROJECT_TEST_PASSED marker" }
        }

        if ($problems.Count -eq 0) {
            Write-Host "pass  $($dir.Name)"
        } else {
            Write-Host "FAIL  $($dir.Name)"
            foreach ($pr in $problems) { Write-Host "      $pr" }
            Write-Host "      --- stdout:"; Write-Host $gotOut
            Write-Host "      --- stderr:"; Write-Host $gotErr
            $failed = $true
        }
    }
} finally {
    Remove-Item $outFile, $errFile -ErrorAction SilentlyContinue
    Remove-Item $tmpCwd -Recurse -ErrorAction SilentlyContinue
}

if ($count -eq 0) {
    Write-Host "==> FAIL: no fixtures found in $projectsDir"
    exit 1
}
if ($failed) {
    Write-Host "==> FAIL: at least one project fixture failed"
    exit 1
}
Write-Host "==> $count project fixtures passed."
