@echo off
rem Starts the game. Drop a disc image on this file, or start it as it is when settings.json names the disc (README.txt).
cd /d "%~dp0"
if "%~1"=="" (eternal-ring.exe) else (eternal-ring.exe --disc "%~f1")
if errorlevel 1 pause
