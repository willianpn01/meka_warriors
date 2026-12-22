# Compilação cruzada para Windows 64 bits a partir do Linux (MinGW-w64).
# Uso: cmake -S . -B <dir> -G Ninja --toolchain cmake/mingw-w64.cmake -DSDL3_DIR=<SDL3 mingw>/lib/cmake/SDL3
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
# Variante posix: threads do C++ completas (a win32 é a padrão no Ubuntu).
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
# Com SDL3.dll, o engine exige PowerShell só para copiar DLLs depois do link; aqui não há e o runtime é estático.
set(_SNESRECOMP_POWERSHELL /bin/true CACHE FILEPATH "sem PowerShell na compilação cruzada")
