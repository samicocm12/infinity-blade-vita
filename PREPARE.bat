@echo off
title Infinity Blade - PS Vita
cd /d "%~dp0"
if not exist "tools\prepare.ps1" goto zip
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\prepare.ps1"
goto end
:zip
echo Unzip the whole download first, then start PREPARE.bat from the unzipped folder.
echo (FR) Decompressez d'abord tout le fichier ZIP, puis lancez PREPARE.bat depuis le dossier obtenu.
:end
echo.
pause
