@echo off
rem Holds the window open when this is double-clicked and something went wrong. See Scripts/README.md for why.
if defined PRED_KEEP_OPEN goto :body
if defined PRED_NO_PAUSE goto :body
echo %cmdcmdline% | "%SystemRoot%\System32\find.exe" /i "%~nx0" >nul || goto :body
set "PRED_KEEP_OPEN=1"
call "%~f0" %*
rem The game started: nothing to read here, so the window goes and only the game is left.
if not errorlevel 1 exit /b 0
echo.
echo [%~n0] finished with code %errorlevel%. Press any key to close this window.
pause >nul
exit /b %errorlevel%
:body

setlocal
set "ROOT=%~dp0..\..\"
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=windows-relwithdebinfo"
set "EXE=%ROOT%build\%PRESET%\bin\ProjectPredation.exe"

if exist "%EXE%" (
    echo [play] Checking for anything that has changed. This can take a few minutes after a big change;
    echo [play] the numbers below count up as it goes.
) else (
    echo [play] First build. This one takes a while; every one after it is seconds.
)

rem A file held for a moment by something else (an antivirus looking at what was just written, LNK1104 "cannot open
rem file") fails a build that goes through the next time, so a failed build is tried again, after a pause to let go of it.
set TRIES=0
:build
call "%~dp0build.cmd" %PRESET% ProjectPredation
if not errorlevel 1 goto :built
set /a TRIES+=1
if %TRIES% geq 4 (
    echo.
    echo [play] The build failed. The errors are above, and the first one is the one that matters.
    exit /b 1
)
echo.
echo [play] That did not go through. Nothing to do here: trying again by itself, %TRIES% of 3...
rem ping, because timeout needs a keyboard to listen to and fails without one
ping -n 6 127.0.0.1 >nul
goto :build
:built

if not exist "%EXE%" (
    echo [play] The build said it worked but there is no game at %EXE%
    exit /b 1
)

echo.
echo [play] Starting.
rem On its own, so this window can close: the game has no console of its own, and what it says is in its log,
rem %APPDATA%\CIRRA\ProjectPredation\Logs\predation.log.
start "" "%EXE%"
endlocal & exit /b 0
