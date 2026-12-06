@echo off
rem Double-click to rebuild ijusthitmyhead.cia (and ijusthitmyhead.3dsx).
rem Runs make inside devkitPro's own MSYS2 bash, which the build needs.
"C:\devkitPro\msys2\usr\bin\bash.exe" -lc "cd /c/Users/Jackson/3ds/apps/ijusthitmyhead && make cia"
echo.
if %errorlevel%==0 (echo Build OK: %~dp0ijusthitmyhead.cia) else (echo BUILD FAILED - see the errors above.)
rem Pause so a double-clicked window stays open; "build_cia.bat nopause" skips it (for terminals).
if /i not "%~1"=="nopause" pause
