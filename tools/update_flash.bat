@echo off
rem Update MoriaDeck from GitHub, build it and flash it on its own (close any idf.py monitor first).
rem NOTE: this puts MoriaDeck in the factory slot, replacing MultiDeck. To run it from MultiDeck instead,
rem copy build\moriadeck.bin (or docs\firmware\MoriaDeck.bin) to the card's firmware folder.
rem RigDeck's settings and data partitions are kept.
cd /d "%~dp0.."
git checkout -- .
git pull
powershell -NoProfile -ExecutionPolicy Bypass -Command ". 'C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1'; $env:IDF_COMPONENT_MANAGER='0'; Set-Location '%~dp0..'; & '%~dp0sync_config.ps1'; idf.py flash 2>&1 | Tee-Object -FilePath tools\flash.log"
echo.
echo Finished. See tools\flash.log
timeout /t 15
