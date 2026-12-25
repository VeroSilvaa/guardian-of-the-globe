@echo off
rem Compila o jogo no Windows, sem launcher. Antes: a ISO na pasta "game" e a pasta "toolpack" aqui (docs\FORK-WINDOWS.md).
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\windows\compilar.ps1"
echo.
pause
