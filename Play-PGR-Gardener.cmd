@echo off
setlocal
set "MODE=-GardenerBehaviorBranches -GardenerNativeCharge"
if /I "%~1"=="waves" set "MODE=-GardenerSourceWaves"
if /I "%~1"=="basic" set "MODE=-GardenerTrainingTrial"
call "%~dp0Play-PGR-Combat.cmd" %MODE% -GardenerOriginalContactVFX -GardenerOriginalWarning %PGR_GARDENER_QA_ARGS%
exit /b %errorlevel%
