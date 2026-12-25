#!/bin/sh
F="-O2 -std=c++17 -static -static-libgcc -static-libstdc++ -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-cast-function-type"
CXX=x86_64-w64-mingw32-g++
x86_64-w64-mingw32-windres core.rc -O coff -o core_res.o &&
$CXX $F -shared -o CDSTrainerCore.dll core.cpp core_res.o -luser32 -lgdi32 &&
$CXX $F -shared -o CDSTrainerLoader.dll loader.cpp -luser32 &&
$CXX $F -municode -mwindows -o CDSTrainer.exe injector.cpp -luser32
