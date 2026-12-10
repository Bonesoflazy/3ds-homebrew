@echo off
rem Double-click to send this app to the 3DS: the same as "make send" in this folder. It builds the .cia if
rem anything changed, finds the 3DS running CIA Receiver (apps\receiver) and sends it; the 3DS installs it.
rem Start the game from the HOME Menu afterwards. If the 3DS isn't found, give the address on its screen:
rem   send.bat 192.168.1.20
setlocal
cd /d "%~dp0"
set "ARGS="
if not "%~1"=="" set "ARGS=IP=%~1"
set CHERE_INVOKING=1
"C:\devkitPro\msys2\usr\bin\bash.exe" -lc "make send %ARGS%"
echo.
if %errorlevel%==0 (echo Done.) else (echo SEND FAILED - see the messages above.)
pause
