@echo off
rem Builds QuickCut and its installer. "Build.cmd small" leaves the large libraries out, then the program downloads them when they're needed.
rem It needs Visual Studio 2022 with C++ and NSIS 3 (https://nsis.sourceforge.io).
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" echo Visual Studio wasn't found.& exit /b 1
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS echo Visual Studio with C++ wasn't found.& exit /b 1

if /i not "%~1"=="small" call ..\QuickCut\libraries\Get.cmd || exit /b 1

"%VS%\MSBuild\Current\Bin\MSBuild.exe" ..\QuickCut.sln /m /nologo /v:minimal /p:Configuration=Release /p:Platform=x64 /t:QuickCut
if errorlevel 1 exit /b 1

rem The runtime of Visual C++ lies beside the program, so nobody has to install it.
set "RUNTIME="
for /d %%d in ("%VS%\VC\Redist\MSVC\14.*") do for /d %%c in ("%%d\x64\Microsoft.VC14*.CRT") do set "RUNTIME=%%c"
if not defined RUNTIME echo The runtime of Visual C++ wasn't found.& exit /b 1
for %%f in (msvcp140.dll msvcp140_1.dll vcruntime140.dll vcruntime140_1.dll) do copy /y "!RUNTIME!\%%f" ..\x64\Release\ >nul

rem The speech recognition is a program of its own in another folder and looks for the runtime there.
if exist ..\x64\Release\libraries\Speech\Release (
	for %%f in (msvcp140.dll vcruntime140.dll vcruntime140_1.dll) do copy /y "!RUNTIME!\%%f" ..\x64\Release\libraries\Speech\Release\ >nul
	for /d %%d in ("!RUNTIME!\..\Microsoft.VC14*.OpenMP") do copy /y "%%d\vcomp140.dll" ..\x64\Release\libraries\Speech\Release\ >nul
)

set "NSIS=%ProgramFiles(x86)%\NSIS\makensis.exe"
if not exist "%NSIS%" set "NSIS=%ProgramFiles%\NSIS\makensis.exe"
if not exist "%NSIS%" echo NSIS wasn't found. Get it from https://nsis.sourceforge.io& exit /b 1
set "SMALL="
if /i "%~1"=="small" set "SMALL=/DSMALL"
"%NSIS%" /V2 %SMALL% QuickCut.nsi
if errorlevel 1 exit /b 1

echo Done: %~dp0QuickCut Setup.exe
