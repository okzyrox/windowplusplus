@echo off

gcc -O2 -c Source/windowplusplus.cpp -o windowplusplus.o || exit /b 1
gcc -O2 -c Source/windowplusplus_opengl.cpp -o windowplusplus_opengl.o || exit /b 1
gcc -O2 -c Source/windowplusplus_ez.cpp -o windowplusplus_ez.o || exit /b 1
gcc -O2 -c Source/windowplusplus_text.cpp -o windowplusplus_text.o || exit /b 1
ar rcs libwindowplusplus.a windowplusplus.o windowplusplus_opengl.o windowplusplus_ez.o windowplusplus_text.o || exit /b 1