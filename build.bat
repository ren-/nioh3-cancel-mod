@echo off
setlocal
cd /d "%~dp0"

rem Compiler: clang-cl by default; set CC=cl to use MSVC's compiler instead.
if not defined CC set CC=clang-cl

rem Assembler: ml64 from PATH, else the newest Visual Studio install.
if not defined ML64 (
    where ml64 >nul 2>&1 && set ML64=ml64
)
if not defined ML64 (
    for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -find VC\Tools\MSVC\**\bin\Hostx64\x64\ml64.exe`) do set ML64="%%i"
)
if not defined ML64 (
    echo ml64.exe not found. Install the Visual Studio C++ build tools or set ML64.
    exit /b 1
)

set OBJDIR=obj
if not exist %OBJDIR% mkdir %OBJDIR%
set CFLAGS=/nologo /EHsc /O2 /MD /DNDEBUG /DWIN32_LEAN_AND_MEAN

echo === Building dinput8.dll ===
%CC% %CFLAGS% /c src/scanner.cpp /Fo%OBJDIR%/scanner.obj
if errorlevel 1 goto :err
%CC% %CFLAGS% /c src/dllmain.cpp /Fo%OBJDIR%/dllmain.obj
if errorlevel 1 goto :err
%ML64% /nologo /c /Fo"%OBJDIR%\stubs.obj" src/stubs.asm
if errorlevel 1 goto :err
%CC% /nologo /LD /Fe%OBJDIR%/dinput8.dll ^
    %OBJDIR%/dllmain.obj %OBJDIR%/scanner.obj %OBJDIR%/stubs.obj ^
    /link kernel32.lib user32.lib
if errorlevel 1 goto :err

echo === Building tests ===
%CC% %CFLAGS% /I"src" /Fe%OBJDIR%/scanner_test.exe test/scanner_test.cpp %OBJDIR%/scanner.obj
if errorlevel 1 goto :err
%CC% %CFLAGS% /Fe%OBJDIR%/load_test.exe test/load_test.cpp /link kernel32.lib
if errorlevel 1 goto :err

echo === Packaging dist ===
if not exist dist mkdir dist
copy /y %OBJDIR%\dinput8.dll dist\dinput8.dll >nul
copy /y cancel.ini dist\cancel.ini >nul
echo === Build successful: dist\dinput8.dll ===
goto :eof

:err
echo Build failed!
exit /b 1