@echo off

:: Examples
set LIBS=-L. -lwindowplusplus -lgdi32 -lole32 -lwindowscodecs -luxtheme
gcc -O2 Examples/Splitting.cpp -o Examples/Splitting.exe -Wl,--subsystem,windows %LIBS% -ISource/ || exit /b 1
