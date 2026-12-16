@echo off
rem
rem make-sdcard.bat - Collects the files for the SD card of a Raspberry Pi in a folder named "sdcard" (Windows)
rem
rem   make-sdcard.bat
rem
rem Downloads the Raspberry Pi firmware from GitHub, and puts it together with the bootloader images, config.txt and
rem cmdline.txt. One card works for all models. Nothing is written to the SD card: copy the files yourself.
rem
rem The bootloader images are taken from the folder of this file (the zip file of a release), or from ..\build
rem (the source). The folder "sdcard" is made next to them. It appears only when all the files are there.
rem
rem Copyright (c) 2026 the Gantry authors
rem SPDX-License-Identifier: MIT
rem
setlocal DisableDelayedExpansion
title Gantry - make the files for the SD card

rem The revision of https://github.com/raspberrypi/firmware to download (the one that Circle Step51.1.1 uses)
set "FIRMWARE=0641c5bf25d185d5bf25d8dcafd1da6dc8fdbf68"
set "BASEURL=https://github.com/raspberrypi/firmware/raw/%FIRMWARE%/boot"
set "CURL=%SystemRoot%\System32\curl.exe"

set "IMAGES=kernel.img kernel7.img kernel8.img kernel8-rpi4.img kernel_2712.img"
set "FILES=bootcode.bin start.elf fixup.dat start4.elf fixup4.dat"
set "FILES=%FILES% bcm2710-rpi-zero-2-w.dtb bcm2710-rpi-cm0.dtb"
set "FILES=%FILES% bcm2711-rpi-4-b.dtb bcm2711-rpi-400.dtb bcm2711-rpi-cm4.dtb"
set "FILES=%FILES% bcm2712-rpi-5-b.dtb bcm2712d0-rpi-5-b.dtb bcm2712-rpi-500.dtb"
set "FILES=%FILES% bcm2712-rpi-cm5-cm5io.dtb bcm2712-rpi-cm5l-cm5io.dtb overlays/bcm2712d0.dtbo"

if not exist "%CURL%" goto no_curl

set "DIR=%~dp0"
if exist "%DIR%kernel*.img" goto found
set "DIR=%~dp0..\build\"
if exist "%DIR%kernel*.img" goto found
goto no_images

:found
set "OUT=%DIR%sdcard"
set "TMPDIR=%DIR%sdcard.tmp"

echo This makes a folder with the files for the SD card of your Raspberry Pi.
echo.
for %%F in (%IMAGES%) do (
	if not exist "%DIR%%%F" (
		set "IMAGE=%%F"
		goto no_image
	)
)
if not exist "%OUT%" goto start
echo This folder is already there:
call :show_path OUT
choice /c YN /n /m "Delete it and make it again? [Y/N] "
if errorlevel 255 goto cancelled
if errorlevel 2 goto cancelled
echo.

:start
if exist "%TMPDIR%" rmdir /s /q "%TMPDIR%"
if exist "%TMPDIR%" goto no_folder
mkdir "%TMPDIR%"
if errorlevel 1 goto no_folder

for %%F in (%FILES%) do (
	call :download "%%F" || goto download_failed
)

for %%F in (%IMAGES%) do (
	echo Copying %%F
	copy /b "%DIR%%%F" "%TMPDIR%\" > nul || goto write_failed
)

rem arm_64bit is for the models with a 64-bit CPU. [pi0] is also read by a Zero 2, so [pi02] comes after it.
echo Writing config.txt
> "%TMPDIR%\config.txt" (
	echo arm_64bit=1
	echo.
	echo [pi4]
	echo kernel=kernel8-rpi4.img
	echo.
	echo [pi1]
	echo arm_64bit=0
	echo.
	echo [pi0]
	echo arm_64bit=0
	echo.
	echo [pi02]
	echo arm_64bit=1
)
if not exist "%TMPDIR%\config.txt" goto write_failed

echo Writing cmdline.txt
> "%TMPDIR%\cmdline.txt" echo loaderdelay=2000
if not exist "%TMPDIR%\cmdline.txt" goto write_failed

if exist "%OUT%" rmdir /s /q "%OUT%"
if exist "%OUT%" goto no_replace
move "%TMPDIR%" "%OUT%" > nul
if errorlevel 1 goto no_replace

echo.
echo Done. Copy everything in "sdcard" to the root folder of your SD card:
call :show_path OUT
start "" explorer.exe "%OUT%"
echo.
pause
exit /b 0

rem Shows the path in the variable %1 (it may contain characters such as &)
:show_path
setlocal EnableDelayedExpansion
echo   !%~1!
endlocal
exit /b 0

rem Downloads one file of the firmware (%1) to the same path in the temporary folder
:download
echo Downloading %~1
"%CURL%" --fail --location --silent --show-error --retry 2 --connect-timeout 20 --create-dirs ^
	--output "%TMPDIR%\%~1" "%BASEURL%/%~1"
exit /b %errorlevel%

:no_curl
echo This script needs curl.exe, which is part of Windows 10 (version 1803 or later) and Windows 11.
goto failed

:no_images
echo The bootloader images ^(kernel*.img^) were not found next to this file.
echo If you downloaded Gantry as a zip file, unpack all of it first, and run this file again.
echo If you have the source, run "make" first.
goto failed

:no_image
echo %IMAGE% was not found in this folder:
call :show_path DIR
goto failed

:no_folder
echo This folder could not be made. Close any program that uses it, and try again:
call :show_path TMPDIR
goto failed

:download_failed
echo.
echo The download failed. Check your internet connection, and try again.
goto clean_up

:write_failed
echo.
echo A file could not be written to this folder:
call :show_path TMPDIR
goto clean_up

:no_replace
echo.
echo The folder "sdcard" could not be replaced. Close any program that uses it, and try again.
goto clean_up

:clean_up
if exist "%TMPDIR%" rmdir /s /q "%TMPDIR%"
goto failed

:cancelled
echo.
echo Cancelled. Nothing was changed.
echo.
pause
exit /b 1

:failed
echo.
pause
exit /b 1
