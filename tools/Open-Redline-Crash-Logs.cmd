@echo off
rem Opens the folder where Redline writes its crash log on this PC (this-run.txt, previous-run.txt, last-crash.txt).
set "LOGS=%LOCALAPPDATA%\Packages\XiRo.Redline_919nkqycvqytm\LocalState\Logs"
if exist "%LOGS%" (
  start "" explorer "%LOGS%"
) else (
  echo No log yet. Start Redline once, then run this again.
  pause
)
