@echo off
chcp 65001 > nul
title ds4 Windows build (MSVC, CPU-only)
setlocal EnableExtensions EnableDelayedExpansion

cd /d "%~dp0"

set "RED=[91m"
set "GREEN=[92m"
set "YELLOW=[93m"
set "RESET=[0m"

REM ---------------------------------------------------------------------------
REM ds4 Windows build. CPU-only: Metal/CUDA/ROCm are not built here, and the
REM ds4-agent frontend (fork/exec/regex/Chrome tooling) is not supported on
REM Windows. The POSIX pieces MSVC lacks come from the force-included
REM ds4_compat.h plus the drop-in headers under compat\.
REM
REM Usage:  build.bat [release|debug] [clean] [avx2] [cuda]
REM   cuda  also builds the CUDA (NVIDIA) backend: compiles ds4_cuda.cu with
REM         nvcc and links cudart/cublas. Set CUDA_ARCH (default "native") to
REM         target a specific GPU, e.g. `set CUDA_ARCH=sm_120`.
REM ---------------------------------------------------------------------------

set "BUILD_MODE=release"
set "TARGET=all"
set "WITH_AVX2=0"
set "WITH_CUDA=0"
REM CUDA target architecture; "native" detects the local GPU. Override with
REM e.g. `set CUDA_ARCH=sm_120` before calling, for cross-building.
if not defined CUDA_ARCH set "CUDA_ARCH=native"

for %%A in (%*) do (
    set "ARG=%%~A"
    if /I "!ARG!"=="debug"   set "BUILD_MODE=debug"
    if /I "!ARG!"=="release" set "BUILD_MODE=release"
    if /I "!ARG!"=="clean"   set "TARGET=clean"
    if /I "!ARG!"=="avx2"    set "WITH_AVX2=1"
    if /I "!ARG!"=="cuda"    set "WITH_CUDA=1"
)

set "OBJDIR=.obj-msvc"

if /I "%TARGET%"=="clean" (
    echo %GREEN%[INFO]%RESET% Cleaning...
    if exist "%OBJDIR%" rmdir /S /Q "%OBJDIR%"
    del /Q ds4.exe ds4-server.exe ds4-bench.exe ds4-eval.exe 2>nul
    del /Q ds4.ilk ds4-server.ilk ds4-bench.ilk ds4-eval.ilk 2>nul
    del /Q ds4.pdb ds4-server.pdb ds4-bench.pdb ds4-eval.pdb 2>nul
    echo %GREEN%[INFO]%RESET% Clean complete.
    exit /b 0
)

REM ---- Locate Visual Studio and load the x64 toolchain -----------------------
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo %RED%[ERROR]%RESET% vswhere.exe not found. Install Visual Studio 2019+ or the VS Build Tools.
    exit /b 1
)

set "VS_VCVARS="
for /f "usebackq tokens=*" %%P in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvars64.bat`) do (
    set "VS_VCVARS=%%P"
)
if not defined VS_VCVARS (
    echo %RED%[ERROR]%RESET% MSVC x64 tools not found via vswhere.
    exit /b 1
)

if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo %GREEN%[INFO]%RESET% Loading MSVC x64 environment...
    call "%VS_VCVARS%"
    if errorlevel 1 (
        echo %RED%[ERROR]%RESET% Failed to initialize MSVC environment.
        exit /b 1
    )
)

REM ---- Compiler / linker flags ----------------------------------------------
REM /FI ds4_compat.h force-includes the Windows shim into every TU.
REM /TC compile as C; /std:c11 for designated initializers etc.
REM Suppressed warnings: macro redefinition (4005), unreferenced param/inline
REM (4100/4101/4505), size_t/int conversions (4244/4267/4146/4334), assignment
REM in conditional (4706), deprecated POSIX/Winsock names (4996 + the *_NO_WARNINGS).
REM CPU build defines DS4_NO_GPU; CUDA build leaves the GPU paths active and
REM adds the CUDA toolkit include dir.
set "DEFS=/DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS /D_WINSOCK_DEPRECATED_NO_WARNINGS"
set "INCS=/I. /Icompat"
if "%WITH_CUDA%"=="1" (
    if not defined CUDA_PATH (
        echo %RED%[ERROR]%RESET% CUDA_PATH is not set; install the CUDA Toolkit.
        exit /b 1
    )
    set "INCS=%INCS% /I"%CUDA_PATH%\include""
) else (
    set "DEFS=%DEFS% /DDS4_NO_GPU"
)
set "WARN=/W3 /wd4005 /wd4100 /wd4101 /wd4146 /wd4244 /wd4267 /wd4334 /wd4505 /wd4706 /wd4996"
set "BASE_CFLAGS=/nologo /TC /utf-8 /std:c11 /FI ds4_compat.h %WARN% %DEFS% %INCS%"

if "%WITH_AVX2%"=="1" set "BASE_CFLAGS=%BASE_CFLAGS% /arch:AVX2"

if /I "%BUILD_MODE%"=="debug" (
    set "CFLAGS=%BASE_CFLAGS% /Od /Zi /MDd /DDEBUG"
    set "LDFLAGS=/DEBUG"
) else (
    set "CFLAGS=%BASE_CFLAGS% /O2 /fp:fast /MD /DNDEBUG"
    set "LDFLAGS="
)

set "LIBS=ws2_32.lib advapi32.lib"
if "%WITH_CUDA%"=="1" set "LIBS=%LIBS% /LIBPATH:"%CUDA_PATH%\lib\x64" cudart.lib cublas.lib"

REM Every unique translation unit, compiled once into %OBJDIR%.
set "SOURCES=ds4.c ds4_distributed.c ds4_ssd.c ds4_cli.c ds4_server.c ds4_bench.c ds4_eval.c ds4_help.c ds4_kvstore.c rax.c linenoise.c"

REM Per-binary object lists (core = ds4 ds4_distributed ds4_ssd [+ds4_cuda]).
set "CORE=%OBJDIR%\ds4.obj %OBJDIR%\ds4_distributed.obj %OBJDIR%\ds4_ssd.obj"
if "%WITH_CUDA%"=="1" set "CORE=%CORE% %OBJDIR%\ds4_cuda.obj"
set "OBJ_CLI=%OBJDIR%\ds4_cli.obj %OBJDIR%\ds4_help.obj %OBJDIR%\linenoise.obj %CORE%"
set "OBJ_SERVER=%OBJDIR%\ds4_server.obj %OBJDIR%\ds4_help.obj %OBJDIR%\ds4_kvstore.obj %OBJDIR%\rax.obj %CORE%"
set "OBJ_BENCH=%OBJDIR%\ds4_bench.obj %OBJDIR%\ds4_help.obj %CORE%"
set "OBJ_EVAL=%OBJDIR%\ds4_eval.obj %OBJDIR%\ds4_help.obj %CORE%"

if exist "%OBJDIR%" rmdir /S /Q "%OBJDIR%"
mkdir "%OBJDIR%"

echo %GREEN%[INFO]%RESET% Building ds4 (mode=%BUILD_MODE% avx2=%WITH_AVX2% cuda=%WITH_CUDA%)...
for %%F in (%SOURCES%) do (
    echo %GREEN%[INFO]%RESET% cl %%F
    cl %CFLAGS% /c "%%~F" /Fo"%OBJDIR%\%%~nF.obj"
    if errorlevel 1 (
        echo %RED%[ERROR]%RESET% Failed to compile %%F
        exit /b 1
    )
)

if "%WITH_CUDA%"=="1" (
    echo %GREEN%[INFO]%RESET% nvcc ds4_cuda.cu ^(arch=%CUDA_ARCH%^)...
    nvcc -arch=%CUDA_ARCH% -O3 --use_fast_math -std=c++17 ^
        -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0601 -D_CRT_SECURE_NO_WARNINGS -D_CRT_NONSTDC_NO_WARNINGS -D_WINSOCK_DEPRECATED_NO_WARNINGS ^
        -Xcompiler "/utf-8 /wd4005 /wd4244 /wd4267 /wd4996" ^
        -I. -Icompat -c ds4_cuda.cu -o "%OBJDIR%\ds4_cuda.obj"
    if errorlevel 1 (
        echo %RED%[ERROR]%RESET% Failed to compile ds4_cuda.cu
        exit /b 1
    )
)

call :link_exe ds4.exe        "%OBJ_CLI%"    || exit /b 1
call :link_exe ds4-server.exe "%OBJ_SERVER%" || exit /b 1
call :link_exe ds4-bench.exe  "%OBJ_BENCH%"  || exit /b 1
call :link_exe ds4-eval.exe   "%OBJ_EVAL%"   || exit /b 1

REM Keep only the binaries; drop intermediates and MSVC link debris.
if exist "%OBJDIR%" rmdir /S /Q "%OBJDIR%"
del /Q *.exp *.lib 2>nul

echo %GREEN%[INFO]%RESET% Build complete:
for %%E in (ds4.exe ds4-server.exe ds4-bench.exe ds4-eval.exe) do (
    if exist "%%E" echo   %CD%\%%E
)
if "%WITH_CUDA%"=="1" (
    echo %YELLOW%[NOTE]%RESET% CUDA build ^(arch=%CUDA_ARCH%^). Needs an NVIDIA GPU + driver at runtime; ds4-agent and distributed inference remain unavailable on Windows.
) else (
    echo %YELLOW%[NOTE]%RESET% CPU-only build. ds4-agent, distributed inference, and GPU backends are not available on Windows.
)
exit /b 0

:link_exe
echo %GREEN%[INFO]%RESET% Linking %~1...
link /nologo %LDFLAGS% /OUT:%~1 %~2 %LIBS%
if errorlevel 1 (
    echo %RED%[ERROR]%RESET% Link failed for %~1
    exit /b 1
)
exit /b 0
