@echo off
rem Measures STRIKEFORCE on this machine and writes the numbers to a file you can
rem send back. Nothing is installed and nothing outside this folder is touched.
setlocal
set OUT=%~dp0measurements.txt
echo STRIKEFORCE measurements > "%OUT%"
echo Machine: %COMPUTERNAME% >> "%OUT%"
echo Date: %DATE% %TIME% >> "%OUT%"
echo. >> "%OUT%"

echo Recording the graphics driver and OpenGL version...
echo --- system --- >> "%OUT%"
wmic path win32_VideoController get Name,DriverVersion,AdapterRAM 2>nul >> "%OUT%"
echo. >> "%OUT%"

echo Version check...
echo --- version --- >> "%OUT%"
STRIKEFORCE.exe --version >> "%OUT%" 2>&1
echo. >> "%OUT%"

echo Measuring 800x600 LOW, nine bots, sixty frames...
echo --- 800x600 LOW --- >> "%OUT%"
STRIKEFORCE.exe --benchmark-5v5 --preset low --width 800 --height 600 >> "%OUT%" 2>&1
echo. >> "%OUT%"

echo Measuring 1280x720 LOW, nine bots, sixty frames...
echo --- 1280x720 LOW --- >> "%OUT%"
STRIKEFORCE.exe --benchmark-5v5 --preset low --width 1280 --height 720 >> "%OUT%" 2>&1
echo. >> "%OUT%"

echo Measuring 1280x720 MEDIUM, nine bots, sixty frames...
echo --- 1280x720 MEDIUM --- >> "%OUT%"
STRIKEFORCE.exe --benchmark-5v5 --preset medium --width 1280 --height 720 >> "%OUT%" 2>&1
echo. >> "%OUT%"

echo Done. The numbers are in measurements.txt next to this file.
echo Send that file back, with a screenshot taken in game with F12.
pause
