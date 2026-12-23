@echo off
rem PC-side strict compile + integration self-test (MinGW gcc).
rem Run from the Bootloader project root: tests\build_test.bat [0|1]
rem   arg 1 = 1 : enable BL_USE_INDICATOR (state LED) and run its self-test
setlocal
set IND=0
if "%~1"=="1" set IND=1
set CF=-std=c99 -Wall -Wextra -Werror -pedantic -Itests/hal_stub -Isdk/Inc -Ibl_app -Iport/f407vg -DBL_CHIP_IS_GD32=1 -DBL_USE_INDICATOR=%IND%
if not exist tests\obj mkdir tests\obj

for %%F in (sdk\Src\main.c sdk\Src\stm32f4xx_hal_msp.c sdk\Src\stm32f4xx_it.c sdk\Src\bl_indicator.c ^
            bl_app\bl_can.c bl_app\bl_core.c bl_app\bl_crc32.c bl_app\bl_fsm.c bl_app\bl_image.c ^
            port\f407vg\bl_port.c port\f407vg\bl_flash_map.c tests\hal_stub\hal_stub.c) do (
  echo CC %%F
  gcc %CF% -c %%F -o tests\obj\%%~nF.o
  if errorlevel 1 goto :fail
)
gcc -std=c99 -Wall -Wextra -Werror -Itests/hal_stub -Isdk/Inc -Ibl_app -Iport/f407vg ^
    -DBL_CHIP_IS_GD32=1 -DBL_USE_INDICATOR=%IND% ^
    -c tests\test_bootloader.c -o tests\obj\test_bootloader.o
if errorlevel 1 goto :fail

gcc -o tests\bootloader_pc_test.exe ^
    tests\obj\bl_can.o tests\obj\bl_core.o tests\obj\bl_crc32.o tests\obj\bl_fsm.o ^
    tests\obj\bl_image.o tests\obj\bl_port.o tests\obj\bl_flash_map.o ^
    tests\obj\stm32f4xx_hal_msp.o tests\obj\stm32f4xx_it.o tests\obj\bl_indicator.o ^
    tests\obj\hal_stub.o tests\obj\test_bootloader.o
if errorlevel 1 goto :fail
tests\bootloader_pc_test.exe
if errorlevel 1 goto :fail
echo [OK] PC self-test passed (BL_USE_INDICATOR=%IND%).
exit /b 0
:fail
echo [FAILED] see errors above.
exit /b 1
