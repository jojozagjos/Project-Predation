@echo off
rem Holds the window open when this is double-clicked. See Scripts/README.md for why.
if defined PRED_KEEP_OPEN goto :body
if defined PRED_NO_PAUSE goto :body
echo %cmdcmdline% | "%SystemRoot%\System32\find.exe" /i "%~nx0" >nul || goto :body
set "PRED_KEEP_OPEN=1"
call "%~f0" %*
echo.
echo [%~n0] finished with code %errorlevel%. Press any key to close this window.
pause >nul
exit /b %errorlevel%
:body
rem Usage: Scripts\Windows\build.cmd [preset] [target]      default preset: windows-debug, default target: everything
rem Configures (if needed) and builds the given CMake preset.
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=windows-debug"
set "TARGET=%~2"
if "%TARGET%"=="" set "TARGET=all"

call "%~dp0vsenv.cmd"
if errorlevel 1 exit /b 1

rem One build at a time: two in one folder undo each other's work.
set "TOLD="
:busy
tasklist /fi "imagename eq ninja.exe" 2>nul | "%SystemRoot%\System32\find.exe" /i "ninja.exe" >nul || goto :free
if not defined TOLD echo [build] Another build is running. Waiting for it to finish...
set "TOLD=1"
ping -n 3 127.0.0.1 >nul
goto :busy
:free

pushd "%~dp0..\.."
cmake --preset %PRESET% --log-level=WARNING
if errorlevel 1 (
    popd
    exit /b 1
)

rem A game that is running holds its own file open, so a new one cannot be written over it. It can be renamed, though.
cmake --build --preset %PRESET% --target %TARGET% -- -n 2>nul | "%SystemRoot%\System32\find.exe" /i "no work to do" >nul && goto :make
if "%TARGET%"=="all" (
    for %%e in (ProjectPredation PredationTests) do call :aside "build\%PRESET%\bin\%%e"
) else (
    call :aside "build\%PRESET%\bin\%TARGET%"
)
:make
cmake --build --preset %PRESET% --target %TARGET%
set "RC=%errorlevel%"
popd
exit /b %RC%

:aside
rem The linker only ever adds to the debug symbols, and stops at a few gigabytes. Past one it starts them afresh.
for %%f in ("%~1.pdb") do call :afresh "%%~f" "%%~zf"
del /q "%~1.running-*.exe" 2>nul
if not exist "%~1.exe" exit /b 0
( (call ) 9>>"%~1.exe" ) 2>nul && exit /b 0
move /y "%~1.exe" "%~1.running-%RANDOM%.exe" >nul 2>&1
exit /b 0

:afresh
set "SIZE=%~2"
if not defined SIZE exit /b 0
if not "%SIZE:~9,1%"=="" del /q "%~1" 2>nul
exit /b 0
