@echo off
setlocal

set IDF_ROOT=F:\esp\v5.5.3\esp-idf
set PROJECT_DIR=F:\Jogos_FPGA\ControleGAMES\esp32-s3
set IDF_PYTHON_ENV_PATH=C:\Users\Imbiriba\.espressif\python_env\idf5.5_py3.12_env

cd /d %IDF_ROOT%
call export.bat
if errorlevel 1 goto :fail

cd /d %PROJECT_DIR%
idf.py build
if errorlevel 1 goto :fail

echo.
echo Build concluido com sucesso.
goto :end

:fail
echo.
echo Falha ao executar o ambiente ou a compilacao.

:end
pause
endlocal
