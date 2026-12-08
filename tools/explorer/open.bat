@echo off
setlocal
cd /d "%~dp0..\.."
python -m tools.explorer.generator serve --extract-if-missing %*
if errorlevel 1 (
    echo.
    echo Freelancer Code Explorer exited with an error.
    pause
)
