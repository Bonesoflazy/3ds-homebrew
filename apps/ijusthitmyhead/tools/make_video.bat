@echo off
rem Drop video files on this to shrink them for the game (settings in make_video.txt).
rem Makes romfs\video\NAME.ijv and romfs\audio\video\NAME.ogg. Needs ffmpeg.
set PY=%LOCALAPPDATA%\Programs\Python\Python312\python.exe
if not exist "%PY%" set PY=python
"%PY%" "%~dp0make_video.py" %*
pause
