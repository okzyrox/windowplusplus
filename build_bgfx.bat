@echo off
setlocal

:: Optional: the bgfx backend and its examples. BGFX_DIR needs to be bgfx with bx and bimg next to it, already built with:
::   ..\bx\tools\bin\windows\genie.exe --with-tools --gcc=mingw-gcc gmake
::   mingw32-make -C .build\projects\gmake-mingw-gcc config=release64 bgfx bimg
:: Changing the shaders also needs shaderc to be built.
if "%BGFX_DIR%"=="" (
    echo BGFX_DIR isn't set
    exit /b 1
)

cd /d "%~dp0"
set BIN=%BGFX_DIR%\.build\win64_mingw-gcc\bin
set SHADERC=%BIN%\shadercRelease.exe
set INCLUDES=-ISource -I"%BGFX_DIR%\include" -I"%BGFX_DIR%\..\bx\include" -I"%BGFX_DIR%\..\bx\include\compat\mingw" -DBX_CONFIG_DEBUG=0
set LIBS=-L. -lwindowplusplus -L"%BIN%" -lbgfxRelease -lbimgRelease -lbxRelease -lgdi32 -lole32 -lwindowscodecs -luxtheme -ldwmapi -lopengl32 -lpsapi

if not exist Examples\shaders\cube.h (
    call "%~dp0Examples\build_shaders.bat" || exit /b 1
)
g++ -std=c++20 -O2 %INCLUDES% -c Source/windowplusplus_bgfx.cpp -o windowplusplus_bgfx.o || exit /b 1
g++ -std=c++20 -O2 -static Examples/BGFXBasic.cpp windowplusplus_bgfx.o -o Examples/BGFXBasic.exe -Wl,--subsystem,windows %INCLUDES% %LIBS% || exit /b 1
g++ -std=c++20 -O2 -static Examples/BGFXSplitting.cpp windowplusplus_bgfx.o -o Examples/BGFXSplitting.exe -Wl,--subsystem,windows %INCLUDES% %LIBS% || exit /b 1
