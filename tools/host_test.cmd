@echo off
rem Build and run the rb_core unit tests with MSVC (no gcc needed).
rem Usage: tools\host_test.cmd   (from the project root)
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist .pio\host mkdir .pio\host
"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > .pio\host\vsdir.txt
set /p VSDIR=<.pio\host\vsdir.txt
if not defined VSDIR (echo MSVC C++ tools not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /Itools\unity_shim /Ilib\rb_core\src ^
   test\test_core\test_main.cpp lib\rb_core\src\*.cpp /Fo.pio\host\ /Fe.pio\host\rb_tests.exe || exit /b 1
.pio\host\rb_tests.exe
