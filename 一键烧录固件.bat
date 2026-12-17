@echo off
title RouterMonitor Flash Tool (CH340 / ESP8266)
cd /d "%~dp0"

set "PYTHON_EXE=%USERPROFILE%\.platformio\penv\Scripts\python.exe"
set "ESPTOOL_PY=%USERPROFILE%\.platformio\packages\tool-esptoolpy\esptool.py"
set "BIN_FILE=%~dp0.pio\build\nodemcuv2\firmware.bin"

echo ========================================================
echo          RouterMonitor 固件一键烧录工具
echo ========================================================
echo.

if exist "%BIN_FILE%" goto CHECK_OK
echo [错误] 未找到固件文件: %BIN_FILE%
pause
exit /b 1

:CHECK_OK
echo [接线提示 - 外置 CH340 手动进入下载模式]
echo   1. CH340 电压跳线请确认在 3.3V: 3V3 接 3V3, GND 接 GND
echo   2. TXD 接板子 RX, RXD 接板子 TX
echo   3. 将板子 IO0 与 GND 短接后再插 USB 上电
echo.

set "COM_PORT=COM10"
set /p "INPUT_PORT=请输入串口号 [直接按回车默认使用 COM10]: "
if not "%INPUT_PORT%"=="" set "COM_PORT=%INPUT_PORT%"

echo.
echo 正在向 %COM_PORT% 烧录 firmware.bin (波特率 115200)...
echo.

"%PYTHON_EXE%" "%ESPTOOL_PY%" --chip esp8266 --port %COM_PORT% --baud 115200 write_flash -fm dout 0x00000 "%BIN_FILE%"
if errorlevel 1 goto FLASH_FAIL

echo.
echo ========================================================
echo  [烧录成功!]
echo  请拔掉 IO0 与 GND 的短接线，重新给小电视断电上电即可开机!
echo  开机后连热点 RouterMonitor 访问 192.168.4.1 即可无线配置!
echo ========================================================
echo.
pause
exit /b 0

:FLASH_FAIL
echo.
echo ========================================================
echo  [烧录失败] 请检查:
echo   1. 串口号是否正确 (设备管理器查看 CH340 的 COM 口)
echo   2. TX 与 RX 是否接反
echo   3. 上电前是否已将 IO0 短接到 GND 进入下载模式
echo   4. Arduino IDE 串口监视器是否已关闭
echo ========================================================
echo.
pause
exit /b 1