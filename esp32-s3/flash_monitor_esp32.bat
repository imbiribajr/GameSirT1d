@echo off
setlocal

set PORT=%1
if "%PORT%"=="" set PORT=COM10

set IDF_ROOT=F:\esp\v5.5.3\esp-idf
set PROJECT_DIR=F:\Jogos_FPGA\ControleGAMES\esp32-s3
set IDF_PYTHON_ENV_PATH=C:\Users\Imbiriba\.espressif\python_env\idf5.5_py3.12_env

cd /d %IDF_ROOT%
call export.bat
if errorlevel 1 goto :fail

cd /d %PROJECT_DIR%
idf.py -p %PORT% flash monitor
if errorlevel 1 goto :fail

goto :end

:fail
echo.
echo Falha ao gravar ou monitorar a placa.

:end
pause
endlocal
