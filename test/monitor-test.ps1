# monitor-test.ps1 - tests gantry --monitor without a reset: that Ctrl+C ends it, and that the application on the
# Raspberry Pi keeps running (Windows PowerShell 5.1; see test/README.md). The test application must be running
# (run-test.sh starts it), and build/gantry.exe must have been built.
#
#   powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/monitor-test.ps1 -Port PORT
#
# The test application counts its ticks (one per second), so a number that goes on shows that it was not reset.
# Prints PASS or FAIL for each item and "failures: N"; the exit code is 0 only when every item passed.
# -CtrlCTo is used only by the script itself: it sends Ctrl+C to the console of the process with this number. This
# takes a process of its own, because it has to leave its console, and then could not print anything.
# Comments are in ASCII: Windows PowerShell 5.1 reads a UTF-8 file without a BOM as the ANSI code page.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
param([string]$Port = "", [int]$CtrlCTo = 0)
$ErrorActionPreference = "Stop"

Add-Type -Namespace GantryTest -Name Console -MemberDefinition @'
[DllImport("kernel32.dll")] public static extern bool FreeConsole();
[DllImport("kernel32.dll")] public static extern bool AttachConsole(uint nProcess);
[DllImport("kernel32.dll")] public static extern bool SetConsoleCtrlHandler(IntPtr pHandler, bool bAdd);
[DllImport("kernel32.dll")] public static extern bool GenerateConsoleCtrlEvent(uint nEvent, uint nGroup);
'@

if ($CtrlCTo -ne 0) {
    [void][GantryTest.Console]::FreeConsole()
    if (-not [GantryTest.Console]::AttachConsole([uint32]$CtrlCTo)) { exit 1 }
    # This process is on the same console now, and must not be ended by the Ctrl+C
    [void][GantryTest.Console]::SetConsoleCtrlHandler([IntPtr]::Zero, $true)
    if (-not [GantryTest.Console]::GenerateConsoleCtrlEvent(0, 0)) { exit 1 }
    exit 0
}

if (-not $Port) { Write-Output "-Port is needed"; exit 2 }
$gantry = Join-Path $PSScriptRoot "..\build\gantry.exe"
if (-not (Test-Path -LiteralPath $gantry)) { Write-Output "build/gantry.exe was not found"; exit 2 }

$END_TIMEOUT_MS = 10000         # a gantry that has not ended by then is stopped
$CTRL_C_EXIT = 0xC000013A       # STATUS_CONTROL_C_EXIT: Windows ended the program because of Ctrl+C

$script:fail = 0

function Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) {
        Write-Output ("PASS {0}" -f $name)
    } else {
        $script:fail++
        Write-Output ("FAIL {0}: {1}" -f $name, $detail)
    }
}

# Start a program on a hidden console of its own
function Start-Hidden([string]$exe, [string]$arguments) {
    $info = New-Object System.Diagnostics.ProcessStartInfo $exe, $arguments
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    return [System.Diagnostics.Process]::Start($info)
}

# Run gantry with --monitor$value. If $ctrlC is set, send Ctrl+C after 3 seconds. Returns the result
function Run-Monitor([string]$value, [bool]$ctrlC) {
    $p = Start-Hidden $gantry "$Port --monitor$value"
    $out = $p.StandardOutput.ReadToEndAsync()
    $err = $p.StandardError.ReadToEndAsync()
    $sent = $false
    try {
        if ($ctrlC -and -not $p.WaitForExit(3000)) {
            $sender = Start-Hidden "powershell.exe" ("-NoProfile -ExecutionPolicy Bypass -File `"{0}`" -CtrlCTo {1}" -f
                $PSCommandPath, $p.Id)
            $sender.WaitForExit()
            $sent = ($sender.ExitCode -eq 0)
        }
        $ended = $p.WaitForExit($END_TIMEOUT_MS)
    } finally {
        if (-not $p.HasExited) { $p.Kill() }
    }
    $p.WaitForExit()
    $ticks = @([regex]::Matches($out.Result, 'gantry-test: tick (\d+)\r?\n') |
        ForEach-Object { [int]$_.Groups[1].Value })
    return [pscustomobject]@{
        Sent = $sent; Ended = $ended; Code = $p.ExitCode; Ticks = $ticks; Error = $err.Result.Trim()
    }
}

# If this script was started with "ignore Ctrl+C", gantry would inherit it
[void][GantryTest.Console]::SetConsoleCtrlHandler([IntPtr]::Zero, $false)

$first = Run-Monitor "" $true
Check "--monitor shows the output of the running application" ($first.Ticks.Count -gt 0) `
    ("no tick (is the test application running? run-test.sh starts it) {0}" -f $first.Error)
Check "Ctrl+C ends --monitor" ($first.Sent -and $first.Ended -and $first.Code -eq [int]$CTRL_C_EXIT) `
    ("sent {0}, ended {1}, exit code 0x{2:X8} {3}" -f $first.Sent, $first.Ended, $first.Code, $first.Error)

$second = Run-Monitor ":2" $false
Check "--monitor:2 ends by itself" ($second.Ended -and $second.Code -eq 0) `
    ("ended {0}, exit code 0x{1:X8} {2}" -f $second.Ended, $second.Code, $second.Error)
$goesOn = $first.Ticks.Count -gt 0 -and $second.Ticks.Count -gt 0 -and $second.Ticks[0] -gt $first.Ticks[-1]
Check "the application keeps running" $goesOn `
    ("ticks {0}, then {1}" -f ($first.Ticks -join " "), ($second.Ticks -join " "))

Write-Output ("failures: {0}" -f $script:fail)
if ($script:fail -ne 0) { exit 1 }
exit 0
