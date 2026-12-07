@echo off
setlocal
cd /d "%~dp0"
where cmake >nul 2>&1 || (echo Install CMake and Visual Studio 2022 C++ Build Tools first. & exit /b 1)
py -3.12 -m venv .venv || exit /b 1
call .venv\Scripts\activate.bat || exit /b 1
python -m pip install -r requirements.txt || exit /b 1
cmake -S . -B build-win -A x64 || exit /b 1
cmake --build build-win --config Release || exit /b 1
copy /y build-win\Release\r7optimizer.dll . || exit /b 1
python selftest.py || exit /b 1
python integration_test.py || exit /b 1
python -m PyInstaller --noconfirm --clean --onedir --name R7DSPOptimizer --add-binary "r7optimizer.dll;." --collect-submodules scipy.special app.py || exit /b 1
dist\R7DSPOptimizer\R7DSPOptimizer.exe --self-test || exit /b 1
copy /y README_RU.md dist\R7DSPOptimizer\README_RU.md || exit /b 1
echo Built and tested: dist\R7DSPOptimizer\R7DSPOptimizer.exe
