@echo off

:: Examples
set LIBS=-L. -lwindowplusplus -lgdi32 -lole32 -lwindowscodecs -luxtheme
gcc -O2 Examples/Splitting.cpp -o Examples/Splitting.exe -Wl,--subsystem,windows %LIBS% -ISource/ || exit /b 1
gcc -O2 Examples/OpenGLBasic.cpp -o Examples/OpenGLBasic.exe -Wl,--subsystem,windows %LIBS% -lopengl32 -ISource/ || exit /b 1
gcc -O2 Examples/OpenGLSplitting.cpp -o Examples/OpenGLSplitting.exe -Wl,--subsystem,windows %LIBS% -lopengl32 -ISource/ || exit /b 1
gcc -O2 Examples/Splitting2.cpp -o Examples/Splitting2.exe -Wl,--subsystem,windows %LIBS% -ISource/ || exit /b 1
gcc -O2 Examples/Animation.cpp -o Examples/Animation.exe -Wl,--subsystem,windows %LIBS% -ISource/ || exit /b 1
gcc -O2 Examples/Dismantle.cpp -o Examples/Dismantle.exe -Wl,--subsystem,windows %LIBS% -ISource/ || exit /b 1