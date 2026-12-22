@echo off
setlocal
set "config=Release"
if not "%~2"=="" goto usage
if "%~1"=="" goto configure
if /i "%~1"=="Release" goto configure
if /i not "%~1"=="Debug" goto usage
set "config=Debug"

:configure
pushd "%~dp0" || exit /b 1
set "cmake="
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%vswhere%" for /f "delims=" %%i in ('"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe') do set "cmake=%%i"
if not defined cmake for %%i in (cmake.exe) do set "cmake=%%~$PATH:i"
if not defined cmake (
    echo Install Visual Studio with Desktop development with C++ and CMake tools. 1>&2
    goto failed
)
"%cmake%" -S . -B build -A x64 || goto failed
"%cmake%" --build build --config %config% --parallel || goto failed
echo Built "%CD%\build\%config%\WindowedRPG.exe"
popd
exit /b 0

:failed
popd
exit /b 1

:usage
echo Usage: build.cmd [Release^|Debug] 1>&2
exit /b 2
