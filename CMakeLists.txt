cmake_minimum_required(VERSION 3.25)
project(CarDealerSimulatorTrainer LANGUAGES CXX RC)

if(NOT MINGW)
  message(FATAL_ERROR "Only MinGW-w64 is supported")
endif()

option(CDS_BUILD_DEMO "Build the screenshot demo" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_SHARED_LIBRARY_PREFIX_CXX "")

add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-function>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-parameter>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-cast-function-type>)

# Players only get the EXE and the two DLLs, so the runtime is linked statically.
add_link_options(-static)

add_library(CDSTrainerCore SHARED src/core.cpp src/core.rc)
target_link_libraries(CDSTrainerCore PRIVATE user32 gdi32)

add_library(CDSTrainerLoader SHARED src/loader.cpp)
target_link_libraries(CDSTrainerLoader PRIVATE user32)

add_executable(CDSTrainer WIN32 src/injector.cpp)
target_link_options(CDSTrainer PRIVATE -municode)
target_link_libraries(CDSTrainer PRIVATE user32)

if(CDS_BUILD_DEMO)
  add_executable(CDSTrainerDemo demo/demo.cpp src/core.rc)
  target_include_directories(CDSTrainerDemo PRIVATE src)
  target_compile_definitions(CDSTrainerDemo PRIVATE UNICODE _UNICODE)
  target_compile_options(CDSTrainerDemo PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fpermissive> $<$<COMPILE_LANGUAGE:CXX>:-w>)
  target_link_options(CDSTrainerDemo PRIVATE -municode)
  target_link_libraries(CDSTrainerDemo PRIVATE user32 gdi32)
endif()
