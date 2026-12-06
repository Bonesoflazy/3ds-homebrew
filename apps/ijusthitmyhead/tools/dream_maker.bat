@echo off
rem Double-click to open the Dream Maker (the dream editor) in Google Chrome (Edge if Chrome isn't installed).
rem In the editor, click "Open folder..." and choose the apps\ijusthitmyhead folder (the one above this tools folder).
set "PAGE=%~dp0dream_maker.html"
if exist "%ProgramFiles%\Google\Chrome\Application\chrome.exe" (
	start "" "%ProgramFiles%\Google\Chrome\Application\chrome.exe" "%PAGE%"
) else if exist "%LocalAppData%\Google\Chrome\Application\chrome.exe" (
	start "" "%LocalAppData%\Google\Chrome\Application\chrome.exe" "%PAGE%"
) else (
	start "" msedge "%PAGE%"
)
