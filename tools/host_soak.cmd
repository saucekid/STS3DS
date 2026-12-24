@echo off
rem Builds the soak (tests\host\test_soak.cpp) with MSVC, in its own object folder. Usage: tools\host_soak.cmd <asan|fast> <sources...>
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
set KIND=%1
set EXTRA=
if "%KIND%"=="asan" set EXTRA=/fsanitize=address /Zi /Fdbuild\soak_asan\
shift
set SRCS=
:loop
if "%~1"=="" goto build
set SRCS=%SRCS% %1
shift
goto loop
:build
if not exist build\soak_%KIND% mkdir build\soak_%KIND%
cl /nologo /MP8 /std:c++20 /O2 /EHsc /W3 /wd4244 /wd4267 /wd4305 /D_CRT_SECURE_NO_WARNINGS %EXTRA% /Isrc /Fobuild\soak_%KIND%\ /Febuild\soak_%KIND%\test_soak.exe tests\host\test_soak.cpp src\core\jrandom.cpp src\core\mapgen.cpp src\core\seed.cpp %SRCS%
if "%KIND%"=="asan" copy /y "%VCToolsInstallDir%bin\Hostx64\x64\clang_rt.asan_dynamic-x86_64.dll" build\soak_asan\ >nul
