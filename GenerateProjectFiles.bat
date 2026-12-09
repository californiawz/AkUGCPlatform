@echo off
setlocal
rem ============================================================
rem  AkUGCPlatform - Generate Visual Studio project files
rem
rem  Usage : GenerateProjectFiles.bat [extra UBT args...]
rem  Note  : If your engine is not at UE_ROOT below, edit it.
rem ============================================================

set "PROJECT_ROOT=%~dp0"
set "UPROJECT=%PROJECT_ROOT%AkUGCPlatform.uproject"
set "UE_ROOT=E:\AkStudio\UnrealEngine"

if not exist "%UE_ROOT%\GenerateProjectFiles.bat" (
    echo [Error] Unreal Engine not found at : "%UE_ROOT%"
    echo         Please fix UE_ROOT at the top of this script.
    exit /b 1
)
if not exist "%UPROJECT%" (
    echo [Error] Project file not found : "%UPROJECT%"
    exit /b 1
)

echo [1/2] Running UnrealBuildTool to generate project files...
call "%UE_ROOT%\GenerateProjectFiles.bat" -project="%UPROJECT%" -game -engine %*
set "RESULT=%ERRORLEVEL%"

if "%RESULT%"=="0" (
    echo.
    echo [OK] Project files generated :
    echo     %PROJECT_ROOT%AkUGCPlatform.sln
    echo     %PROJECT_ROOT%AkUGCPlatform.slnx
) else (
    echo.
    echo [FAILED] GenerateProjectFiles exited with code %RESULT%.
    echo          See UBT log for details.
)
exit /b %RESULT%
