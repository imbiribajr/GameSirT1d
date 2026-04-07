@echo off
setlocal

set PORT=%1
if "%PORT%"=="" (
    echo Informe a COM da USB nativa do ESP32-S3.
    echo Exemplo: monitor_esp32.bat COM6
    goto :end
)

set IDF_ROOT=F:\esp\v5.5.3\esp-idf
set PROJECT_DIR=F:\Jogos_FPGA\ControleGAMES\esp32-s3
set IDF_PYTHON_ENV_PATH=C:\Users\Imbiriba\.espressif\python_env\idf5.5_py3.12_env

cd /d %IDF_ROOT%
call export.bat
if errorlevel 1 goto :fail

cd /d %PROJECT_DIR%
idf.py -p %PORT% monitor
if errorlevel 1 goto :fail

goto :end

:fail
echo.
echo Falha ao iniciar o monitor serial pela USB nativa.

:end
pause
endlocal
