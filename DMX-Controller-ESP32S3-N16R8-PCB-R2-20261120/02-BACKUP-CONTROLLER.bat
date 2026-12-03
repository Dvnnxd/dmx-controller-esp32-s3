@echo off
setlocal
cd /d "%~dp0"
"%~dp0runtime\python.exe" -I "%~dp0tools\upload.py" backup
set "RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %RESULT%
