@echo off
chcp 65001 >nul
setlocal
rem H70 REV3 설정 웹앱 실행: 로컬 서버를 켜고 Chrome(없으면 Edge)으로 연다.
rem 이 파일이 있는 폴더를 그대로 연다.

set PORT=8770
set URL=http://localhost:%PORT%/

where python >nul 2>nul
if errorlevel 1 (
  echo Python을 찾지 못했습니다. https://www.python.org 에서 설치한 뒤 다시 실행하세요.
  pause
  exit /b 1
)

rem 이미 서버가 켜져 있으면 브라우저만 연다
netstat -ano | findstr /r /c:":%PORT% .*LISTENING" >nul
if errorlevel 1 (
  start "H70 설정 서버 (창을 닫으면 꺼짐)" /min python "%~dp0serve.py" %PORT%
  timeout /t 1 /nobreak >nul
)

set CHROME=%ProgramFiles%\Google\Chrome\Application\chrome.exe
if not exist "%CHROME%" set CHROME=%ProgramFiles(x86)%\Google\Chrome\Application\chrome.exe
if not exist "%CHROME%" set CHROME=%LocalAppData%\Google\Chrome\Application\chrome.exe
if exist "%CHROME%" (
  start "" "%CHROME%" "%URL%"
) else (
  start "" msedge "%URL%"
)
endlocal
