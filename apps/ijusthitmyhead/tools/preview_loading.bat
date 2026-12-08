@echo off
rem Double-click to remake gfx\loading_preview.gif from gfx\loading.png (the loading picture between dreams) and
rem open it. Uses the loading_* settings in romfs\ui.txt. Save your painting first.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0preview_loading.ps1"
if errorlevel 1 (
	echo.
	echo The preview could not be made. See the message above.
	pause
	exit /b 1
)
if not exist "%~dp0..\gfx\loading_preview.gif" (
	echo The preview could not be made: is ffmpeg installed?
	pause
	exit /b 1
)
start "" "%~dp0..\gfx\loading_preview.gif"
