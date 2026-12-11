@echo off
rem Opens the ESP-IDF 6.1 PowerShell in this folder (as RigDeck and MultiDeck do).
powershell -NoExit -ExecutionPolicy Bypass -Command ". 'C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1'; $env:IDF_COMPONENT_MANAGER='0'; Set-Location '%~dp0'"
