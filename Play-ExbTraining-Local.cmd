@echo off
setlocal
set "EXB_ENGINE=UnrealEditor.exe"
if defined UE_ROOT set "EXB_ENGINE=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe"
if defined PGR_UE_EDITOR set "EXB_ENGINE=%PGR_UE_EDITOR%"
if not exist "%EXB_ENGINE%" (
    where.exe "%EXB_ENGINE%" >nul 2>&1
    if errorlevel 1 (echo Set UE_ROOT or PGR_UE_EDITOR to your UE 5.8 installation. & exit /b 2)
)
cd /d "%~dp0"
"%EXB_ENGINE%" "%CD%\PGRCombat.uproject" /Game/LocalTraining/Scene00001ExbArt/L_NanamiTraining -game -d3d12 -windowed -ResX=1440 -ResY=810 -OvernightCamera3=encoded -EnablePlugins=ExbTraining -ExbCamera3 -NoLiveCoding -NoSplash -DisablePlugins=ModelContextProtocol,EditorToolset,AndroidFileServer %*
exit /b %errorlevel%
