@echo off
rem OpenNighthawk's library: double-click to see what it holds; add a part with, for example,
rem   library.cmd -MacSource "D:\Mac\F-117A.sit"     library.cmd -Mt32Roms "D:\ROMs"     library.cmd -Game "C:\GOG Games\F-117A"     library.cmd -Manual "D:\Manual.pdf"
rem (tools in setup\tools; the library itself is the library folder beside this file).
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup\tools\library.ps1" %*
if "%~1"=="" pause
