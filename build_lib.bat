@echo off

gcc -O2 -c Source/windowplusplus.cpp -o windowplusplus.o || exit /b 1
ar rcs libwindowplusplus.a windowplusplus.o || exit /b 1