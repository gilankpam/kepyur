@echo off
rem Kepyur on Windows: double-click to scan for video or watch a channel (scripts\windows\kepyur.ps1).
title Kepyur
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\windows\kepyur.ps1"
