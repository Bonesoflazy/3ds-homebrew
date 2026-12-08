@echo off
rem Drop .cia files on this (or run: send_cia.bat game.cia [more.cia] [--ip 192.168.x.x]) to send them to a 3DS
rem running CIA Receiver (apps\receiver), which installs them. Needs Python (see CLAUDE.md).
set "PY=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
if not exist "%PY%" set "PY=py"
"%PY%" -I "%~dp0send_cia.py" %*
echo.
pause
