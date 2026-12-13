@echo off
chcp 936 >nul
setlocal EnableDelayedExpansion

rem ============================================================
rem  ESP32 中继器 刷写辅助脚本 (esptool)
rem  用法：改下面 PORT / CHIP，把编译产物 bin 放到本目录，双击选菜单
rem ============================================================

rem >>> 按实际情况修改 <<<
set PORT=COM3
set CHIP=esp32s2
set BAUD=921600
rem 合并固件文件名（导出的 single combined bin）；分立镜像用默认名
set COMBINED_BIN=combined.bin

set DIR=%~dp0

where esptool >nul 2>nul
if errorlevel 1 (
  echo [错误] 没找到 esptool，请先执行: pip install esptool
  pause
  exit /b 1
)

:menu
cls
echo ============================================
echo   ESP32 刷写脚本   端口=%PORT%  芯片=%CHIP%
echo ============================================
echo   1. 擦除整片 Flash
echo   2. 烧录合并固件 (%COMBINED_BIN%)
echo   3. 烧录分立镜像 (bootloader/partitions/app)
echo   4. 退出
echo.
set /p choice=请输入选项:

if "%choice%"=="1" goto erase
if "%choice%"=="2" goto combined
if "%choice%"=="3" goto split
if "%choice%"=="4" exit /b 0
goto menu

:erase
echo.
esptool --chip %CHIP% --port %PORT% erase_flash
echo.
pause
goto menu

:combined
if not exist "%DIR%%COMBINED_BIN%" (
  echo [错误] 找不到 %DIR%%COMBINED_BIN%
  pause
  goto menu
)
echo.
esptool --chip %CHIP% --port %PORT% --baud %BAUD% write_flash 0x0 "%DIR%%COMBINED_BIN%"
echo.
pause
goto menu

:split
if not exist "%DIR%bootloader.bin" (
  echo [错误] 同目录缺少 bootloader.bin / partitions.bin / app.bin
  pause
  goto menu
)
echo.
esptool --chip %CHIP% --port %PORT% --baud %BAUD% write_flash ^
  0x1000 "%DIR%bootloader.bin" ^
  0x8000 "%DIR%partitions.bin" ^
  0x10000 "%DIR%app.bin"
echo.
pause
goto menu
