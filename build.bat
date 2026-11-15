@echo off
setlocal
set "PATH=%~dp0..\atanua2-deps\w64devkit\bin;%PATH%"
cd /d "%~dp0"
make -j8 %*
