@echo off
rem Builds the release files (docs\firmware\MoriaDeck.bin, moriadeck-full.bin, otadata.bin, manifest) with ESP-IDF 6.1.
rem Log: tools\release.log. Commit docs and version.txt afterwards.
cd /d "%~dp0.."
git checkout -- .
git pull
powershell -NoProfile -ExecutionPolicy Bypass -Command ". 'C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1'; $env:IDF_COMPONENT_MANAGER='0'; & '%~dp0sync_config.ps1'; & .\release.ps1 2>&1 | Tee-Object tools\release.log"
timeout /t 10
