@echo off
setlocal

:: Compiles the bgfx example shaders for each renderer. 
:: NOTE: Needs SHADERC and BGFX_DIR to be set.
cd /d "%~dp0\shaders"
call :compile vertex vs_cube || exit /b 1
call :compile fragment fs_cube || exit /b 1
copy /y /b *.part cube.h >nul || exit /b 1
del *.part
exit /b 0

:compile
call :one %1 %2 dxbc windows s_5_0 || exit /b 1
call :one %1 %2 dxil windows s_6_0 || exit /b 1
call :one %1 %2 spv windows spirv || exit /b 1
call :one %1 %2 glsl windows 430 || exit /b 1
exit /b 0

:one
"%SHADERC%" -i "%BGFX_DIR%\src" --varyingdef varying.def.sc --type %1 --platform %4 -p %5 -O 3 -f %2.sc -o %2_%3.part --bin2c %2_%3 || exit /b 1
exit /b 0
