@echo off
setlocal
pushd "%~dp0." || exit /b 1
if not exist "PGRCombat.exe" (popd & exit /b 2)
set "PGR_TRAINING=/Game/LocalTraining/Scene00001ExbArt/L_NanamiTraining -ExbCamera3 -OvernightCamera3=encoded"
if /I "%~1"=="-standard" set "PGR_TRAINING=/Game/Maps/Training/Nanami/L_NanamiTraining"
"PGRCombat.exe" %PGR_TRAINING% -d3d12 -ini:Engine:[Audio]:PlatformHeadroomDB=-6.0 -audio -AudioMixer -windowed -ResX=1440 -ResY=810 %* -NanamiLevel=80 -NanamiGrade=14 -GardenLevel=80 -GardenHP=150000 -NanamiWeapon512326 -NanamiGardener -NanamiSpar -GardenerOriginalWarning -NanamiRank=SSS
set "PGR_RESULT=%errorlevel%"
popd
exit /b %PGR_RESULT%
