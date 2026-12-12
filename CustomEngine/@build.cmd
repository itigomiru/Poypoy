@echo off
setlocal enabledelayedexpansion
chcp 65001 >nul

set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=Debug

pushd "%~dp0"

set "PREMAKE=%~dp0..\BaseProject2026_0711_end\bin\premake5.exe"
if not exist "%PREMAKE%" (
    echo Error: premake5.exe not found at "%PREMAKE%".
    popd
    exit /b 1
)

echo [1/2] Generating project files...
"%PREMAKE%" vs2026
if %errorlevel% neq 0 (
    echo Error: Project generation failed.
    popd
    exit /b %errorlevel%
)

echo [2/2] Building solution %CONFIG%...
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "MSBUILD="
for /f "usebackq tokens=*" %%a in (`"%VSWHERE%" -latest -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%a"
if not defined MSBUILD (
    echo Error: MSBuild.exe not found.
    popd
    exit /b 1
)

if exist "CustomEngine.slnx" (
    "%MSBUILD%" "CustomEngine.slnx" /p:Configuration=%CONFIG% /p:Platform=x64 -m /verbosity:minimal
) else if exist "CustomEngine.sln" (
    "%MSBUILD%" "CustomEngine.sln" /p:Configuration=%CONFIG% /p:Platform=x64 -m /verbosity:minimal
) else (
    echo Error: solution file not found.
    popd
    exit /b 1
)

if %errorlevel% neq 0 (
    echo Build failed.
    popd
    exit /b %errorlevel%
)

:: Copy Assimp DLL + its dependencies next to the exe (required at runtime)
copy /Y "C:\school\tools\vcpkg\installed\x64-windows\bin\*.dll" "bin\" >nul
if %errorlevel% neq 0 (
    echo Warning: failed to copy assimp DLL.
)

echo Build successful.
popd
exit /b 0
