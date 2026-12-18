# ─────────────────────────────────────────────────────────────────────────────
# run_testsuite.ps1 <path-to-basic256.exe>
#
# Runs TestSuite/testsuite_ci.kbs headlessly via `basic256 -s` and fails the
# CI step if the interpreter crashes/errors OR if any test assertion failed.
#
# A failed assertion does NOT change basic256's exit code -- BASIC-256's
# `end` statement is a normal, deliberate stop, used both when
# testsuite_common_include.kbs's same()/different()/etc. helpers detect a
# failure (they print "fail" then call `end`) and on the success path at the
# end of testsuite_ci.kbs. So this script checks the captured output for the
# literal word "fail" and for the final "BASIC256_TESTSUITE_CI_PASSED"
# marker, in addition to the exit code (which still catches a genuine
# interpreter crash/script-load error).
#
# Then each program in TestSuite/CompileErrors must stop with exactly the
# COMPILE ERROR its "# expect:" line names: compile errors cannot be caught
# from inside a BASIC-256 program, so they are tested one program each.
# ─────────────────────────────────────────────────────────────────────────────
param(
    [Parameter(Mandatory = $true)]
    [string]$Basic256Exe
)

$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$testSuiteDir = Resolve-Path (Join-Path $scriptDir "..\..\TestSuite")
$basic256FullPath = (Resolve-Path $Basic256Exe).Path

# This runs *before* packaging, straight from the raw build tree:
# windeployqt (which stages Qt6's DLLs *and* its platforms\qwindows.dll
# plugin next to the exe) only runs in the later packaging step, so without
# this the exe fails to load at all (STATUS_DLL_NOT_FOUND) because it can't
# find Qt6Core.dll etc., and even if it could, QApplication would then fail
# to find a platform plugin. build_windows.ps1 exports QT_DIR pointing at
# the aqtinstall Qt6 tree; put its bin/ on PATH and point Qt at its plugins.
if ($env:QT_DIR) {
    $env:PATH = "$env:QT_DIR\bin;$env:PATH"
    $env:QT_PLUGIN_PATH = "$env:QT_DIR\plugins"
}

Write-Host "==> Running TestSuite (unattended subset) via: $basic256FullPath -s testsuite_ci.kbs"

Push-Location $testSuiteDir
try {
    $output = & $basic256FullPath "-s" "testsuite_ci.kbs" 2>&1 | Out-String
    $exitCode = $LASTEXITCODE
} finally {
    Pop-Location
}

Write-Host $output

$failed = $false

if ($exitCode -ne 0) {
    Write-Host "==> FAIL: basic256 exited with code $exitCode (interpreter error/crash)"
    $failed = $true
}

if ($output -match "(?m)\bfail\b") {
    Write-Host "==> FAIL: at least one test assertion printed 'fail'"
    $failed = $true
}

if ($output -notmatch "BASIC256_TESTSUITE_CI_PASSED") {
    Write-Host "==> FAIL: final 'BASIC256_TESTSUITE_CI_PASSED' marker not found (script stopped early)"
    $failed = $true
}

Write-Host "==> Checking the programs in TestSuite/CompileErrors"
$errFile = Join-Path ([IO.Path]::GetTempPath()) ("basic256-compileerror-" + [Guid]::NewGuid() + ".txt")
$outFile = "$errFile.out"
try {
    foreach ($f in Get-ChildItem (Join-Path $testSuiteDir "CompileErrors") -Filter *.kbs | Sort-Object Name) {
        $expect = ""
        foreach ($l in Get-Content $f.FullName) {
            if ($l.StartsWith("# expect: ")) { $expect = $l.Substring(10).Trim(); break }
        }
        $p = Start-Process -FilePath $basic256FullPath -ArgumentList "-s", ('"' + $f.Name + '"') `
            -WorkingDirectory $f.DirectoryName -RedirectStandardOutput $outFile -RedirectStandardError $errFile `
            -NoNewWindow -PassThru -Wait
        $got = (Get-Content $errFile, $outFile | Where-Object { $_ -match "COMPILE ERROR" } | Select-Object -First 1)
        if ($null -eq $got) { $got = "" }
        $got = $got.Trim()
        if ($expect -ne "" -and $got -ceq $expect) {
            Write-Host "pass  $($f.Name)"
        } else {
            Write-Host "FAIL  $($f.Name)"
            Write-Host "      expected: $expect"
            Write-Host "      got:      $got"
            $failed = $true
        }
    }
} finally {
    Remove-Item $errFile, $outFile -ErrorAction SilentlyContinue
}

if ($failed) {
    exit 1
}

Write-Host "==> TestSuite passed."
