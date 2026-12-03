@echo off
setlocal
if not defined PGR_UE_EDITOR set "PGR_UE_EDITOR=%ProgramFiles%\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
set "UE=%PGR_UE_EDITOR%"
if not exist "%UE%" (echo UE 5.8 missing: "%UE%" & exit /b 2)
if not exist "%~dp0PGRCombat.uproject" (echo PGRCombat.uproject missing & exit /b 2)
if not defined PGR_QA_DDC set "PGR_QA_DDC=%~dp0DerivedDataCache"
set "PGR_MODE="
if /I "%~1"=="-effects" set "PGR_MODE=-OvernightAttack02OriginalGlow -S03OriginalSolids -YellowSourceCoverage -YellowMuteDerived"
if /I "%~1"=="-economy" set "PGR_MODE=-PGRStudyYellowEconomy -PGRStudyStrictYellowEntry -PGRStudyAxeSettlement"
if /I "%~1"=="-reactions" set "PGR_MODE=-PGRAxeResolvedHit34 -PGRResolvedDownPreview -PGRResolvedRisePreview"
if /I "%~1"=="-camera3" set "PGR_MODE=-OvernightCamera3=encoded"
pushd "%~dp0" || exit /b 2
"%UE%" "%~dp0PGRCombat.uproject" /Game/Maps/Training/Nanami/L_NanamiTraining -game -windowed -ResX=1440 -ResY=648 -NoLiveCoding -DisablePlugins=ModelContextProtocol,EditorToolset,AndroidFileServer -ddc=InstalledNoZenLocalFallback "-LocalDataCachePath=%PGR_QA_DDC%" %PGR_MODE% %*
set "PGR_EXIT=%errorlevel%"
popd
exit /b %PGR_EXIT%
