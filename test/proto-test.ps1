# proto-test.ps1 - error-case tests of the Gantry bootloader protocol (version 11), straight over the serial port
# (Windows PowerShell 5.1; see test/README.md). The bootloader must be waiting at the boot baud
# (BOOTBAUD_DEFAULT in config.mk, 115200 by default).
#
#   powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/proto-test.ps1 -Port PORT [-Base 0x8000]
#       [-ScreenMax 1500000] [-Only GROUP,GROUP]
#   powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/proto-test.ps1 -ListGroups
#
# -Only runs only the named groups of items (-ListGroups prints their names). Every group starts and ends with
# the bootloader waiting at the boot baud, so its answers are the same as in a run of all groups.
# -Base is where the test image goes: the bootloader's KERNEL_BASE, 0x80000 (64-bit, default) or 0x8000 (32-bit).
# The image has no start address, so the bootloader jumps to KERNEL_BASE, which must be the start of the data.
# -ScreenMax is the build's limit of 'B' while it shows the screen (screen.h SCREEN_MAX_BAUD): by default 3000000
# with -Base 0x80000 (kernel8.img, kernel8-rpi4.img) and 1500000 with 0x8000; give 1500000 for kernel_2712.img.
# Whether the bootloader shows a screen is asked first with 'S' (Get-Screen): B2000000 is refused only with a
# screen and a limit of 1500000.
# Prints PASS or FAIL for each item and "failures: N"; the exit code is 0 only when every item passed.
# Comments are in ASCII: Windows PowerShell 5.1 reads a UTF-8 file without a BOM as the ANSI code page.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
param([string]$Port = "", [string]$Base = "0x80000", [int]$ScreenMax = 0, [string]$Only = "", [switch]$ListGroups)
$ErrorActionPreference = "Stop"

$groups = @("command", "verbose", "echo", "speed", "record", "address", "eof", "restart", "baud")
if ($ListGroups) { Write-Output ($groups -join " "); exit 0 }
if (-not $Port) { Write-Output "-Port is needed"; exit 2 }
if ($Only) {
    $selected = @($Only.Split(",") | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    foreach ($g in $selected) {
        if ($groups -notcontains $g) {
            Write-Output ("Unknown group: {0} (groups: {1})" -f $g, ($groups -join " "))
            exit 2
        }
    }
} else {
    $selected = $groups
}
function On([string]$g) { return ($selected -contains $g) }

$Ready = "#READY:1 "            # the banner of protocol 1

# The boot baud, read from the line "BOOTBAUD_DEFAULT=<baud>" of config.mk (the Makefiles build with it).
# The file is UTF-8, so the encoding is given: Windows PowerShell 5.1 would read it as ANSI.
$configLine = Get-Content -Encoding UTF8 (Join-Path $PSScriptRoot "..\config.mk") |
    Where-Object { $_ -match '^BOOTBAUD_DEFAULT=\d+$' } | Select-Object -First 1
if (-not $configLine) { throw "no BOOTBAUD_DEFAULT=<baud> line in config.mk" }
$BootBaud = [int]($configLine -replace '^BOOTBAUD_DEFAULT=', '')

$baseAddr = [Convert]::ToInt64($Base, 16)
if ($ScreenMax -eq 0) { $ScreenMax = if ($baseAddr -eq 0x80000) { 3000000 } else { 1500000 } }
if ($baseAddr -lt 0x2000 -or $baseAddr -ge 0x90000 -or ($baseAddr -band 0xFFFF) -gt 0xFFF0) {
    throw "-Base must be 0x2000 to 0x8FFFF, with 16 bytes left in its 64 KB segment (0x8000 or 0x80000)"
}

$sp = New-Object System.IO.Ports.SerialPort $Port, $BootBaud, ([System.IO.Ports.Parity]::None), 8,
    ([System.IO.Ports.StopBits]::One)
$sp.DtrEnable = $false
$sp.RtsEnable = $false
$sp.ReadTimeout = 50
$sp.Encoding = [System.Text.Encoding]::GetEncoding(28591)
$sp.Open()

$script:fail = 0

# --- The serial port

function Send-Bytes([byte[]]$b) { $sp.Write($b, 0, $b.Length) }
function Send-Text([string]$s) { Send-Bytes ([System.Text.Encoding]::ASCII.GetBytes($s)) }

# What came in $ms ms
function Read-Raw([int]$ms) {
    $sb = New-Object System.Text.StringBuilder
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    while ($sw.ElapsedMilliseconds -lt $ms) {
        $n = $sp.BytesToRead
        if ($n -gt 0) { [void]$sb.Append($sp.ReadExisting()) } else { Start-Sleep -Milliseconds 2 }
    }
    return $sb.ToString()
}

# The same without the log lines ("#LOG:<line>"), which come before an answer
function Strip-Log([string]$s) { return $s -replace '(?m)^#LOG:[^\r\n]*\r\n', '' }
function Read-For([int]$ms) { return Strip-Log (Read-Raw $ms) }

# The bytes that restart the bootloader: $count x 0x80, then 'R'
function Get-RestartSignal([int]$count) { return ,([byte[]]((@(0x80) * $count) + [int][char]'R')) }

# The restart signal of gantry (512 x 0x80), until the banner comes. Returns the banner line.
function Restart {
    $signal = Get-RestartSignal 512
    for ($t = 0; $t -lt 30; $t++) {
        Send-Bytes $signal
        $r = Read-For 150
        if ($r -match "#READY:[^\r]*\r\n") { return $Matches[0].Trim() }
    }
    throw "no READY"
}

# --- Records

# One record as sent: '=', the length, the address (2 bytes), the type, the data and the checksum
function Rec([int]$addr, [int]$type, [byte[]]$data) {
    $l = New-Object System.Collections.Generic.List[byte]
    $l.AddRange([byte[]]($data.Length, (($addr -shr 8) -band 0xFF), ($addr -band 0xFF), $type))
    foreach ($d in $data) { $l.Add($d) }
    $sum = 0; foreach ($x in $l) { $sum += $x }
    $l.Add([byte]((256 - ($sum -band 0xFF)) -band 0xFF))
    $l.Insert(0, [byte][char]'=')
    return ,$l.ToArray()
}

function Join([object[]]$recs) {
    $l = New-Object System.Collections.Generic.List[byte]
    foreach ($r in $recs) { $l.AddRange([byte[]]$r) }
    return ,$l.ToArray()
}

# CRC-32 (zlib) of the records as sent, as in "#EOF:ok 0x<CRC-32>"
function Crc32([byte[]]$b) {
    $c = 0xFFFFFFFFL
    foreach ($x in $b) {
        $c = $c -bxor $x
        for ($k = 0; $k -lt 8; $k++) {
            if ($c -band 1) { $c = ($c -shr 1) -bxor 0xEDB88320L } else { $c = $c -shr 1 }
        }
    }
    return $c -bxor 0xFFFFFFFFL
}

$baseHigh = ($baseAddr -shr 24) -band 0xFF              # upper 16 bits of -Base (the comma binds before -band)
$baseLow = ($baseAddr -shr 16) -band 0xFF
$ext = Rec 0 4 ([byte[]]($baseHigh, $baseLow))
$data = Rec ($baseAddr -band 0xFFFF) 0 ([byte[]](0x00,0x00,0x00,0x14, 1,2,3,4, 5,6,7,8, 9,10,11,12))
$eof = Rec 0 1 ([byte[]]@())
$good = Join @($ext, $data, $eof)
$goodEof = "#EOF:ok 0x{0:X8}\r\n" -f (Crc32 $good)       # 0x90551D8C at 0x80000, 0xDC2CE4DA at 0x8000

# --- Items

# Prints PASS when $got matches $pattern, else FAIL
function Expect([string]$name, [string]$got, [string]$pattern) {
    $g = $got -replace "`r", '\r' -replace "`n", '\n'
    if ($got -match $pattern) {
        Write-Output "PASS $name : $g"
    } else {
        Write-Output "FAIL $name : got '$g' expected /$pattern/"
        $script:fail++
    }
}

# Sends $text and expects $pattern. Leaves the bootloader waiting.
function Test-Text([string]$name, [string]$text, [string]$pattern) {
    Send-Text $text
    Expect $name (Read-For 200) $pattern
    Restart | Out-Null
}

# 'Z' with the size (by default that of the records) and the name line (the bootloader shows the name in the status
# line), then the records
function Send-Records([byte[]]$records, [int]$size = $records.Length) {
    Send-Text ("Z" + $size + "`nproto-test.hex`n")
    Send-Bytes $records
}

# Sends records and expects $pattern. Leaves the bootloader waiting.
function Test-Records([string]$name, [byte[]]$records, [string]$pattern, [int]$size = $records.Length) {
    Send-Records $records $size
    Expect $name (Read-For 200) $pattern
    Restart | Out-Null
}

# A 16-byte record at $addr (any address: the upper 16 bits go in an extended linear address record) must be
# refused with "#ERR:address <addr>". Leaves the bootloader waiting.
function Test-Address([string]$name, [long]$addr) {
    $high = Rec 0 4 ([byte[]]((($addr -shr 24) -band 0xFF), (($addr -shr 16) -band 0xFF)))
    $rec = Rec ([int]($addr -band 0xFFFF)) 0 ([byte[]](1..16))
    Test-Records $name (Join @($high, $rec, $eof)) ("#ERR:address 0x{0:X}\r\n" -f $addr)
}

# Whether the bootloader shows a screen. 'S' (take the screen) answers "#ERR:noscreen" without one, else
# "#SCREEN:<width> <height> <bytes> 0x<CRC-32>" and <bytes> bytes, which are read and dropped. The limit of 'B'
# (screen.h SCREEN_MAX_BAUD) asks the same screen_is_active (). Returns "<width>x<height>", or "" without a screen.
# Leaves the bootloader waiting.
function Get-Screen {
    Send-Text "S"
    $s = ""
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    while ($s.IndexOf("`n") -lt 0 -and $sw.ElapsedMilliseconds -lt 5000) {
        if ($sp.BytesToRead -gt 0) { $s += $sp.ReadExisting() } else { Start-Sleep -Milliseconds 2 }
    }
    $end = $s.IndexOf("`n")
    if ($end -lt 0) { throw "no answer to S" }
    $line = $s.Substring(0, $end + 1)
    if ($line -eq "#ERR:noscreen`r`n") {
        Restart | Out-Null
        return ""
    }
    if ($line -notmatch "^#SCREEN:(\d+) (\d+) (\d+) 0x[0-9A-Fa-f]+\r\n$") {
        throw ("unexpected answer to S: " + ($line -replace "`r", '\r' -replace "`n", '\n'))
    }
    $size = $Matches[1] + "x" + $Matches[2]
    $bytes = [long]$Matches[3]
    $got = $s.Length - ($end + 1)
    $limit = 3000 + $bytes * 10 * 1000 / $BootBaud      # ms: 10 bits a byte at the boot baud, and a margin
    $sw.Restart()
    while ($got -lt $bytes -and $sw.ElapsedMilliseconds -lt $limit) {
        if ($sp.BytesToRead -gt 0) { $got += $sp.ReadExisting().Length } else { Start-Sleep -Milliseconds 2 }
    }
    if ($got -ne $bytes) { throw ("S sent {0} bytes after its line, not {1}" -f $got, $bytes) }
    Restart | Out-Null
    return $size
}

Write-Output ("READY line: " + (Restart) + (", test image at 0x{0:X}" -f $baseAddr))
Write-Output ("Groups: " + ($selected -join ","))
# The screen is read before the other groups fill its log (more to send at the boot baud). Only "baud" needs it.
if (On "baud") {
    $screen = Get-Screen
    $refuse2M = $screen -and $ScreenMax -lt 2000000
    if ($screen) { $shown = "$screen, limit $ScreenMax" } else { $shown = "none" }
    if ($refuse2M) { $must = "refused" } else { $must = "accepted" }
    Write-Output "Screen: $shown (B2000000 must be $must)"
}

# Every group starts and ends with the bootloader waiting for a command at the boot baud, so that any of them can run
# alone with the same answers.
if (On "command") {
    Test-Text "unknown command" "Y" "#ERR:command 0x59\r\n"
    # 'C' compares a file on the SD card with a size (1 to 96 MB) and a CRC-32. A bad number is refused before the
    # SD card is opened.
    Test-Text "C size 0" "C/gst/x`n0`n0`n" "#ERR:number 0x43\r\n"
    Test-Text "C size over 96 MB" "C/gst/x`n100663297`n0`n" "#ERR:number 0x43\r\n"
    Test-Text "C CRC-32 overflow" "C/gst/x`n10`n4294967296`n" "#ERR:number 0x43\r\n"
    Test-Text "C after Z" "Z10`nproto-test.hex`nC" "#ERR:command 0x43\r\n"
    # 'F' and 'X' are not commands (they were in earlier versions).
    Test-Text "F refused" "F" "#ERR:command 0x46\r\n"
    Test-Text "X refused" "X" "#ERR:command 0x58\r\n"
    # 'P' refuses the name of the temporary file that 'W' uses to replace a file (before it opens the SD card).
    Test-Text "P to the temporary file" "P/gst/gantry.tmp`n" "#ERR:path\r\n"
    Test-Text "bad number" "B12a`n" "#ERR:number 0x42\r\n"
    Test-Text "size 0" "Z0`n" "#ERR:number 0x5A\r\n"
    Test-Text "number overflow" "Z12345678901`n" "#ERR:number 0x5A\r\n"
    # A name line follows the size (0x20 to 0x7E, 1 to 255 characters).
    Test-Text "empty name" "Z10`n`n" "#ERR:name 0x5A\r\n"
    Test-Text "name with a tab" "Z10`nbad`tname`n" "#ERR:name 0x5A\r\n"
    Test-Text "name of 256 characters" ("Z10`n" + ("n" * 256) + "`n") "#ERR:name 0x5A\r\n"
    # 'Z' refuses a kernel whose name (without the extension) is that of a kernel*.img the bootloader cannot start,
    # before any record (the 32-bit versions and a 64-bit kernel). The 64-bit versions of the Pi 3 and 4 start both.
    if ($baseAddr -eq 0x8000) {
        Test-Text "Z of a 64-bit kernel name" "Z10`nkernel8.hex`n" "#ERR:bits 64\r\n"
    } else {
        Test-Text "Z of a 32-bit kernel name taken" "Z10`nKERNEL7.HEX`n" "^$"
    }
    Test-Text "Z of another name taken" "Z10`nkernel8.hex.bak`n" "^$"
    Send-Bytes $good
    Expect "record before Z" (Read-For 200) "#ERR:command 0x3D\r\n"
    Restart | Out-Null
    Test-Text "second Z" "Z10`nproto-test.hex`nZ10`nx`n" "#ERR:command 0x5A\r\n"
    Test-Text "B after Z" "Z10`nproto-test.hex`nB921600`n" "#ERR:command 0x42\r\n"
    # 'S' (screenshot) and 'V' (verbose log) are refused after 'Z'.
    Test-Text "S after Z" "Z10`nproto-test.hex`nS" "#ERR:command 0x53\r\n"
    Test-Text "V after Z" "Z10`nproto-test.hex`nV" "#ERR:command 0x56\r\n"
}
if (On "verbose") {
    # 'V' before 'Z' is answered; the bootloader then waits for the next command (a lone R restarts).
    # The log line of the command comes before the answer (after the held 'R' of the restart).
    Send-Text "V"
    $r = Read-Raw 300
    $log = "#LOG:Command V: turn on verbose log\r\n"
    Expect "V answered" (Strip-Log $r) "^#VERBOSE:ok\r\n$"
    Expect "V log line before the answer" $r "^(#LOG:[^\r]*\r\n)*$log#VERBOSE:ok\r\n$"
    Send-Text "R"
    Expect "R after V restarts" (Read-For 300) "^$Ready"
}
if (On "echo") {
    # 'E' (gantry --baudscan) echoes its data after "#ECHO:ok 0x<CRC-32>", then waits for the next
    # command. All 256 byte values, also 0x80, 'R', CR and LF, are data there.
    Test-Text "E 0" "E0`n" "#ERR:number 0x45\r\n"
    $echo = [byte[]](0..255)
    $echoText = $sp.Encoding.GetString($echo)
    $echoLine = "#ECHO:ok 0x{0:X8}" -f (Crc32 $echo)
    Send-Text "E256`n"
    Send-Bytes $echo
    $got = Read-For 300
    if ($got -ceq ($echoLine + "`r`n" + $echoText)) {
        Write-Output "PASS E echoes : $echoLine\r\n and the 256 bytes"
    } else {
        $length = $got.Length
        Write-Output "FAIL E echoes : got $length characters, expected $echoLine\r\n and the 256 bytes"
        $script:fail++
    }
    Send-Text "R"
    Expect "R after E restarts" (Read-For 300) "^$Ready"
    Test-Text "E after Z" "Z10`nproto-test.hex`nE" "#ERR:command 0x45\r\n"
}
if (On "speed") {
    # 'K' (gantry --baudscan) switches like 'B'; only the screen log differs. "K0" ends the speed check
    # without an answer, and the bootloader waits for the next command (a lone R restarts).
    Test-Text "K bad number" "K12a`n" "#ERR:number 0x4B\r\n"
    Send-Text "K0`n"
    Expect "K0 no answer" (Read-For 300) "^$"
    Send-Text "R"
    Expect "R after K0 restarts" (Read-For 300) "^$Ready"
    Test-Text "K after Z" "Z10`nproto-test.hex`nK" "#ERR:command 0x4B\r\n"
    # A refusal does not enter the error state (the banner follows).
    Send-Text "K4000000`n"
    Expect "K4000000 cannot generate" (Read-For 300) "^#ERR:baud\r\n$Ready"
}
if (On "record") {
    Test-Records "record type 06" (Join @((Rec 0 6 ([byte[]]@())), $eof)) "#ERR:record 0x6\r\n"
    $bad = [byte[]]$good.Clone()
    $bad[$ext.Length + 5] = $bad[$ext.Length + 5] -bxor 0xFF
    Test-Records "checksum" $bad "#ERR:checksum\r\n"
    $sizeError = "#ERR:size {0}\r\n" -f $good.Length
    Test-Records "size too small" $good $sizeError ($good.Length - 1)
    Test-Records "size too large" $good $sizeError ($good.Length + 5)
    Test-Records "empty" $eof "#ERR:empty\r\n"
    $entry = Rec 0 5 ([byte[]](0x00, 0x09, 0x00, 0x00))
    Test-Records "entry outside" (Join @($ext, $data, $entry, $eof)) "#ERR:entry 0x90000\r\n"
}
if (On "address") {
    Test-Records "address below kernel" (Join @((Rec 0x1000 0 ([byte[]](1..4))), $eof)) "#ERR:address 0x1000\r\n"
    # The bootloader (0x800000-0x81FFFF) and the top of the stack (0x7FF0000-0x7FFFFFF) cannot be written, also
    # not by a record that only crosses their ends (src/bootloader/ihex.c address_ok; the same addresses in every
    # version).
    Test-Address "address in the bootloader" 0x800000
    Test-Address "address into the bootloader" 0x7FFFF8
    Test-Address "address out of the bootloader" 0x81FFF8
    Test-Address "address in the stack top" 0x7FF0000
    Test-Address "address into the stack top" 0x7FEFFF8
    Test-Address "address out of the stack top" 0x7FFFFF8
}
if (On "eof") {
    Test-Records "good image" $good $goodEof
    Send-Text ("Z" + $good.Length + "`n" + ("n" * 255) + "`n")
    Send-Bytes $good
    Expect "good image with a name of 255 characters" (Read-For 200) $goodEof
    # After EOF only 'J' (start) and 'R' are taken: 'D' (delete on the SD card) and 'G' (read from the SD card)
    # are refused.
    Test-Text "D after EOF refused" "D10001`n" "#ERR:command 0x44\r\n"
    Send-Records $good
    [void](Read-For 200)
    Test-Text "G after EOF refused" "G" "#ERR:command 0x47\r\n"
    Send-Records $good
    [void](Read-For 200)
    Test-Text "lower-case g" "g" "#ERR:command 0x67\r\n"
}
if (On "restart") {
    # After an error, a lone 'R' must not restart; 64 x 0x80 + 'R' must.
    Send-Text "Y"
    [void](Read-For 200)
    Send-Text "R"
    Expect "lone R after error ignored" (Read-For 300) "^$"
    Send-Bytes (Get-RestartSignal 64)
    Expect "64 x 0x80 + R restarts" (Read-For 300) $Ready
    # Not in the error state: a lone R restarts.
    Send-Text "R"
    Expect "lone R restarts" (Read-For 300) "^$Ready"
    # 0x80, CR and LF are read and dropped while the bootloader waits for a command: no answer, and no error state.
    Send-Bytes ([byte[]](0x80, 13, 13, 10, 10, 13, 13, 10, 10))
    Expect "0x80, CR and LF ignored" (Read-For 300) "^$"
    Send-Text "R"
    Expect "no error after 0x80, CR and LF" (Read-For 300) "^$Ready"
}
if (On "baud") {
    # B refusals do not enter the error state (the banner follows).
    Send-Text "B4000000`n"
    Expect "B4000000 cannot generate" (Read-For 300) "^#ERR:baud\r\n$Ready"
    Send-Text "B2000000`n"
    if (-not $refuse2M) {
        # Without a screen (or under the limit) the bootloader switches; sending at the boot baud breaks it back
        # to the boot baud.
        Expect "B2000000 accepted" (Read-For 300) "^#BAUD:ok\r\n"
        Restart | Out-Null
    } else {
        Expect "B2000000 too fast for the screen" (Read-For 300) "^#ERR:baud\r\n$Ready"
    }
    # A framing error inside the number of 'B' (the parity bit 0 takes the stop bit's place; the digit itself is
    # right).
    Send-Text "B11520"
    Start-Sleep -Milliseconds 50
    $sp.Parity = [System.IO.Ports.Parity]::Space
    Send-Text "0"
    Start-Sleep -Milliseconds 50
    $sp.Parity = [System.IO.Ports.Parity]::None
    Send-Text "`n"
    Expect "framing error in B number" (Read-For 300) "^#ERR:framing\r\n$"
    Restart | Out-Null
    # Baud switch, an error at the new baud, and the restart signal at the boot baud, which the bootloader sees
    # as a break and goes back to the boot baud (921600 must be more than 1.25 times the boot baud).
    Send-Text "B921600`n"
    Expect "B921600" (Read-For 200) "#BAUD:ok\r\n"
    $sp.BaudRate = 921600
    $banner = ""
    for ($t = 0; $t -lt 10 -and -not $banner; $t++) {
        Send-Text "`r`r`r`n`n`n"
        if ((Read-For 50) -match $Ready) { $banner = $Ready }
    }
    Expect "READY at 921600" $banner $Ready
    Send-Text "Q"
    Expect "error at 921600" (Read-For 200) "#ERR:command 0x51\r\n"
    $sp.BaudRate = $BootBaud
    $back = ""
    try { $back = Restart } catch { }
    Expect "break back to the boot baud" $back "^$Ready"
}

$sp.Close()
if ($Only) { $note = " (only " + ($selected -join ",") + ")" } else { $note = "" }
Write-Output "failures: $script:fail$note"
if ($script:fail -gt 0) { exit 1 }
exit 0
