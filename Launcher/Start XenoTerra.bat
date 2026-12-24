@echo off
setlocal

set "LAUNCHER=%~dp0XenoTerraLauncher.hta"

if not exist "%LAUNCHER%" (
    echo XenoTerra Launcher was not found at:
    echo "%LAUNCHER%"
    echo.
    echo Make sure XenoTerraLauncher.hta is in the Launcher folder.
    pause
    exit /b 1
)

start "" "%SystemRoot%\System32\mshta.exe" "%LAUNCHER%"
endlocal
