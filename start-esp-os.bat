@echo off
cd /d "%~dp0host"
if not exist node_modules\esp-web-tools (
  echo Instaluji webovy zavadec...
  call npm install
)
node server.js
pause
