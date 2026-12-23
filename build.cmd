@echo off
setlocal
cd /d "%~dp0"
docker run --rm --network none -v "%CD%:/work" -w /work devkitpro/devkita64:latest make -j4 package
if errorlevel 1 goto failed
if not exist dist\switch\riitarrd\riitarrd.nro goto failed
echo Copy the switch folder inside dist to your SD root.
pause
exit /b 0
:failed
echo Build failed. Check Docker Desktop and the first error above.
pause
exit /b 1
