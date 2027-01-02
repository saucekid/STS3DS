@echo off
rem Drag a PC mod's .jar onto this file: the folder for the SD card is in build\mods.
if "%~1"=="" (echo Drag a mod's .jar file onto this one. & pause & exit /b 1)
set PYTHONIOENCODING=utf8
"%~dp0..\.venv\Scripts\python.exe" "%~dp0convert.py" %*
pause
