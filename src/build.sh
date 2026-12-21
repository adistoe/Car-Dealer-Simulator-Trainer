#!/bin/sh
F="-O2 -std=c++17 -static -static-libgcc -static-libstdc++ -Wall -Wextra -Wno-unused-function -Wno-unused-parameter"
CXX=x86_64-w64-mingw32-g++
$CXX $F -shared -o CDTrainerCore.dll core.cpp -lcomctl32 -luser32 -lgdi32 &&
$CXX $F -shared -o CDTrainerLoader.dll loader.cpp -luser32 &&
$CXX $F -municode -mwindows -o CDTrainer.exe injector.cpp -luser32
