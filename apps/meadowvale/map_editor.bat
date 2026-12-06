@echo off
rem Double-click to open the Meadowvale map editor in Google Chrome (Edge if Chrome isn't installed).
rem In the editor, click "Open folder..." and choose this folder (apps\meadowvale).
set "PAGE=%~dp0maps\editor\map_editor.html"
if exist "%ProgramFiles%\Google\Chrome\Application\chrome.exe" (
	start "" "%ProgramFiles%\Google\Chrome\Application\chrome.exe" "%PAGE%"
) else if exist "%LocalAppData%\Google\Chrome\Application\chrome.exe" (
	start "" "%LocalAppData%\Google\Chrome\Application\chrome.exe" "%PAGE%"
) else (
	start "" msedge "%PAGE%"
)
