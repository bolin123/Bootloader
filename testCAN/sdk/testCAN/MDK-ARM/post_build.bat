@echo off
rem Keil Build Output decodes captured stdout with the system ANSI code page (CP936/GBK),
rem so blpack_cli.exe must emit GBK bytes. Do NOT use chcp 65001 here.
chcp 936 >nul
setlocal EnableDelayedExpansion
cd /d "%~dp0"

rem ==========================================================================
rem  Post-build script - Keil Options for Target / User / After Build #2
rem
rem  Input - same folder as this .bat / the .uvprojx:
rem    <OutputName>.bin       raw APP bin from fromelf, User Program #1.
rem                          Passed by Keil as @L.bin (arg 4) or auto-detected:
rem                          the only .bin whose size is NOT 32768 B.
rem    Bootloader_F407VG.bin  raw BOOT bin, size MUST equal bootSize 32768 B,
rem                          last 8 bytes = 0xFF, Node_ID inject area
rem  Output - release\, regenerated every build:
rem    FW_DTxx_Nx_vM.m_XXXXXXXX.bin   APP upgrade package, one-device-one-package
rem    MERGE_f407vg_Nx_vM.m.bin       production image, BOOT + APP_INFO + APP
rem    _pack_receipt.txt / *_receipt.txt
rem
rem  Usage: post_build.bat [node] [devtype] [ver] [app_bin]
rem         Keil After Build #2: post_build.bat 3 5 1.3 @L.bin
rem         arg 4 omitted -> auto-detect APP bin in this folder
rem ==========================================================================

set "CHIP=f407vg"
set "NODE=3"
set "DEVTYPE=5"
set "VER=1.3"
set "SN=0"
set "HW=0"
set "APP_BIN="
set "BOOT_SIZE=32768"
set "BLPACK=blpack_cli.exe"
set "REL_DIR=release"

if not "%~1"=="" set "NODE=%~1"
if not "%~2"=="" set "DEVTYPE=%~2"
if not "%~3"=="" set "VER=%~3"
if not "%~4"=="" set "APP_BIN=%~4"
if defined APP_BIN goto :have_app
call :autodetect_app
if errorlevel 1 goto :fail
:have_app
if "%APP_BIN:~0,1%"=="@" (
    echo [FAIL] arg 4 is an unexpanded Keil key sequence: %APP_BIN%
    echo        @L.bin only expands inside Keil Options for Target / User.
    goto :fail
)
set "MERGE_NAME=MERGE_%CHIP%_N%NODE%_v%VER%.bin"

echo.
echo ===== [post_build] build upgrade package and production image =====
echo   chip=%CHIP%  node=%NODE%  devtype=%DEVTYPE%  ver=%VER%

if not exist "%BLPACK%" (
    echo [FAIL] blpack_cli.exe not found: %BLPACK%
    goto :fail
)
if not exist "%APP_BIN%" (
    echo [FAIL] raw APP bin not found: %CD%\%APP_BIN%
    echo        Check Keil AfterMake fromelf --bin command, User Program #1.
    echo        Or pass the correct name as arg 4, e.g. post_build.bat 3 5 1.3 @L.bin
    goto :fail
)

rem ---- detect raw BOOT bin by exact size = bootSize ----
set "BOOT_BIN="
set "BOOT_CNT=0"
for %%F in (*.bin) do (
    if /i not "%%~nxF"=="%APP_BIN%" (
        if %%~zF EQU %BOOT_SIZE% (
            set "BOOT_BIN=%%~fF"
            set /a BOOT_CNT+=1
        )
    )
)
if "%BOOT_CNT%"=="0" (
    echo [FAIL] no %BOOT_SIZE%-byte Bootloader raw bin in this folder.
    echo        Copy Bootloader\MDK-ARM\Out\Bootloader_F407VG.bin to: %CD%
    echo        Existing .bin files:
    dir /b *.bin
    goto :fail
)
if not "%BOOT_CNT%"=="1" (
    echo [FAIL] %BOOT_CNT% files of size %BOOT_SIZE% found; keep exactly one.
    goto :fail
)
echo   BOOT raw : %BOOT_BIN%
echo   APP  raw : %CD%\%APP_BIN%

if not exist "%REL_DIR%" mkdir "%REL_DIR%"
if not exist "%REL_DIR%" (
    echo [FAIL] cannot create output dir: %CD%\%REL_DIR%
    goto :fail
)
del /q "%REL_DIR%\FW_DT*.bin" "%REL_DIR%\_pack_receipt.txt" "%REL_DIR%\MERGE_*.bin" "%REL_DIR%\MERGE_*_receipt.txt" 2>nul

echo.
echo [1/4] pack APP upgrade file ...
"%BLPACK%" pack --chip %CHIP% --node %NODE% --devtype %DEVTYPE% --ver %VER% ^
    --sn %SN% --hw %HW% --app "%APP_BIN%" --out "%REL_DIR%" --force
if errorlevel 1 goto :fail_pack

set "FWPKG="
for %%F in ("%REL_DIR%\FW_DT*.bin") do set "FWPKG=%%~fF"
if not defined FWPKG (
    echo [FAIL] pack produced no FW_DT*.bin
    goto :fail_pack
)
echo       package: %FWPKG%

echo.
echo [2/4] verify upgrade package ...
"%BLPACK%" verify --chip %CHIP% --file "%FWPKG%"
if errorlevel 1 goto :fail_pack

rem --devtype/--ver omitted on purpose: merge reads them from the package head
echo.
echo [3/4] merge production image ...
"%BLPACK%" merge --chip %CHIP% --node %NODE% --boot "%BOOT_BIN%" ^
    --app "%FWPKG%" --out "%REL_DIR%\%MERGE_NAME%" --force
if errorlevel 1 goto :fail_merge

echo.
echo [4/4] merge-verify production image ...
"%BLPACK%" merge-verify --chip %CHIP% --file "%REL_DIR%\%MERGE_NAME%" --node %NODE%
if errorlevel 1 goto :fail_merge

echo.
echo ===== [post_build] DONE =====
echo   APP upgrade file : %FWPKG%
echo   production image : %CD%\%REL_DIR%\%MERGE_NAME%
echo   burn base addr   : 0x08000000
echo   node / devtype / ver : %NODE% / %DEVTYPE% / %VER%
echo   NOTE: merge takes DevType/Ver from package head, so both always match.
endlocal
exit /b 0

:autodetect_app
rem  APP raw bin = the only .bin here whose size is NOT BOOT_SIZE
set "APP_CNT=0"
set "APP_BIN="
for %%F in (*.bin) do if %%~zF NEQ %BOOT_SIZE% (
    set "APP_BIN=%%~nxF"
    set /a APP_CNT+=1
)
if "!APP_CNT!"=="1" (
    echo   APP bin auto-detected : !APP_BIN!
    exit /b 0
)
echo [FAIL] cannot auto-detect APP bin, !APP_CNT! candidates found.
echo        Pass it as arg 4, e.g. post_build.bat 3 5 1.3 @L.bin
echo        Or keep exactly one .bin different from %BOOT_SIZE% bytes here.
dir /b *.bin
exit /b 1

:fail_pack
echo [FAIL] package generation or verify failed; no merge image produced.
goto :fail
:fail_merge
echo [FAIL] merge image generation or read-back verify failed.
goto :fail
:fail
echo [post_build] aborted; release folder cleared, no deliverables produced.
del /q "%REL_DIR%\FW_DT*.bin" "%REL_DIR%\_pack_receipt.txt" "%REL_DIR%\MERGE_*.bin" "%REL_DIR%\MERGE_*_receipt.txt" 2>nul
endlocal
exit /b 1
