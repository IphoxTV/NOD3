@echo off
title NOD3 - AVVIA TEST
cd /d "%~dp0"
echo.
echo  NOD3 - test completo sul tuo PC
echo  Non chiudere questa finestra finche non finisce.
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0AVVIA-TEST.ps1"
echo.
echo  Finito. Il report da mandare a Brio e' REPORT-ULTIMO.zip
echo  in questa cartella (caricalo su Drive o in chat).
echo.
pause
