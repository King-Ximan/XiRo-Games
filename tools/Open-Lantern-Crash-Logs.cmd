@echo off
rem Opens the folder where Lantern Over Victoria writes its crash log on this PC (this-run.txt, previous-run.txt, last-crash.txt).
set "LOGS=%LOCALAPPDATA%\Packages\XiRo.LanternOverVictoria_919nkqycvqytm\LocalState\Logs"
if exist "%LOGS%" (
  start "" explorer "%LOGS%"
) else (
  echo No log yet. Start Lantern Over Victoria once, then run this again.
  pause
)
