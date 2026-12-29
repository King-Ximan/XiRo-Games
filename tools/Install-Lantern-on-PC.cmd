@echo off
rem Installs XiRo: Lantern Over Victoria (package XiRo.LanternOverVictoria) on a Windows 10 or 11 PC: trusts the
rem test certificate (Windows asks to allow it), then installs the game and its VCLibs dependency.
rem Run it from the unzipped release folder.
cd /d "%~dp0"
set FOUND=
for /d %%D in (*_x64_Test) do (
  set FOUND=1
  powershell -NoProfile -ExecutionPolicy Bypass -File "%%D\Install.ps1"
)
if not defined FOUND echo Could not find the Lantern_..._x64_Test folder next to this file. Unzip the whole release first.
echo.
echo When it says Success, open XiRo: Lantern Over Victoria from the Start menu.
pause
