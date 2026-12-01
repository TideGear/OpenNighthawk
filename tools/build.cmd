@echo off
rem Configure and build with MSVC + Ninja. Usage: tools\build.cmd [extra cmake -D args]
setlocal enabledelayedexpansion
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
rem The compiler the project was proven with (Visual Studio 2026 Build Tools) is used when it is there. F117R_VCVARS names another
rem vcvars64.bat; failing both, vswhere finds any Visual Studio with the C++ tools (a different compiler than the proven one: say so).
set "PROVEN_VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
set "VCVARS=%PROVEN_VCVARS%"
if defined F117R_VCVARS set "VCVARS=%F117R_VCVARS%"
if exist "%VCVARS%" goto havevc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" ( echo ERROR: vcvars64.bat not found; install the Visual Studio C++ Build Tools or set F117R_VCVARS & exit /b 1 )
:havevc
if /i not "%VCVARS%"=="%PROVEN_VCVARS%" echo [build] using %VCVARS%, not the compiler the project was proven with
call "%VCVARS%" >nul
cd /d "%ROOT%"
rem The working copy lives in a synced folder and build output does not
rem belong there: the sync client locks objects mid-build and uploads every
rem one. `build` is a junction to local disk, made here on first use.
if not exist build\ (
    rem Separate checkouts need separate CMake caches. Pass the source path
    rem through the environment so spaces and quotes are never executable.
    set "F117R_SOURCE_ROOT=%ROOT%\"
    for /f %%H in ('powershell -NoProfile -Command "$h=[System.Security.Cryptography.SHA256]::Create(); [BitConverter]::ToString($h.ComputeHash([Text.Encoding]::UTF8.GetBytes($env:F117R_SOURCE_ROOT.ToLowerInvariant()))).Replace('-','').Substring(0,12)"') do set "F117R_BUILD_KEY=%%H"
    if not defined F117R_BUILD_KEY ( echo ERROR: cannot identify checkout & exit /b 1 )
    set "F117R_BUILD_LOCAL=%USERPROFILE%\f117-recomp-local\build-!F117R_BUILD_KEY!"
    if not exist "!F117R_BUILD_LOCAL!" mkdir "!F117R_BUILD_LOCAL!"
    mklink /J build "!F117R_BUILD_LOCAL!" >nul
    if errorlevel 1 exit /b 1
)
rem The log lives in this checkout's own build directory: a shared temp file let a build in another
rem worktree overwrite it, and a scan of the wrong log printed BUILD OK.
set "LOG=%ROOT%\build\f117r-build.log"
del /q build\*.old.* 2>nul

rem F117R_BUILD_TARGET=f117a builds only that target (experiment cycles: the 60 test executables are not relinked); unset, everything is built, as the gate needs.
set "F117R_TGT="
if defined F117R_BUILD_TARGET set "F117R_TGT=--target %F117R_BUILD_TARGET%"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo %*
if errorlevel 1 exit /b 1

rem A failed build is retried while the failure is a locked file: the sync
rem client intermittently holds an object or output open. Any other
rem failure is reported at once. The log is scanned as well as the exit
rem code, which has been seen to report success after a failed link.
for /l %%A in (1,1,30) do (
  cmake --build build %F117R_TGT% > "%LOG%" 2>&1
  set "RC=!ERRORLEVEL!"
  findstr /C:"ninja: build stopped" /C:"FAILED:" /C:"fatal error" "%LOG%" >nul
  if errorlevel 1 (set "SCAN=0") else (set "SCAN=1")
  if "!RC!"=="0" if "!SCAN!"=="0" (
    type "%LOG%"
    echo BUILD OK
    exit /b 0
  )
  findstr /C:"Permission denied" /C:"C1041" /C:"LNK1104" /C:"LNK1168" /C:"LNK1201" "%LOG%" >nul
  if errorlevel 1 (
    type "%LOG%"
    echo BUILD FAILED
    exit /b 1
  )
  echo [build] attempt %%A hit a locked file; retrying
  for /f "tokens=8" %%F in ('findstr /C:"LNK1168: cannot open" "%LOG%"') do (
    if exist "build\%%F" ren "build\%%F" "%%F.old.%%A" 2>nul
  )
  ping -n 11 127.0.0.1 >nul
)
type "%LOG%"
echo BUILD FAILED ^(still locked after 30 attempts^)
exit /b 1
