cmake_minimum_required(VERSION 3.25)
project(CarDealerSimulatorTrainer LANGUAGES CXX RC)

if(NOT MINGW)
  message(FATAL_ERROR "Only MinGW-w64 is supported")
endif()

option(CDS_BUILD_DEMO "Build the screenshot demo" OFF)
option(CDS_BUILD_TESTS "Build the unit tests" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_SHARED_LIBRARY_PREFIX_CXX "")

include_directories(src)
add_compile_definitions(UNICODE _UNICODE)
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-parameter>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-cast-function-type>)

# Players only get the EXE and the two DLLs, so the runtime is linked statically.
add_link_options(-static)

set(CORE_SOURCES
  src/core/app.cpp
  src/core/job_state.cpp
  src/core/jobs.cpp
  src/core/main.cpp
  src/core/pending_repairs.cpp
  src/core/polling.cpp
  src/core/sale_job.cpp
  src/core/sale_queue.cpp
  src/core/settings.cpp
  src/core/spawn_job.cpp
  src/core/vehicle_locks.cpp
  src/game/area_loading.cpp
  src/game/auto_sell.cpp
  src/game/contracts.cpp
  src/game/device_apps.cpp
  src/game/diagnostics.cpp
  src/game/extras.cpp
  src/game/items.cpp
  src/game/negotiation.cpp
  src/game/paint.cpp
  src/game/parking.cpp
  src/game/photo.cpp
  src/game/png.cpp
  src/game/poll.cpp
  src/game/repair.cpp
  src/game/safes.cpp
  src/game/sale_ads.cpp
  src/game/showroom.cpp
  src/game/snapshot.cpp
  src/game/spawn.cpp
  src/game/teleport.cpp
  src/game/tow_transporter.cpp
  src/game/trucks.cpp
  src/game/vehicles.cpp
  src/game/world.cpp
  src/lang/german.cpp
  src/lang/lang.cpp
  src/ui/activity.cpp
  src/ui/commands.cpp
  src/ui/connection.cpp
  src/ui/controls.cpp
  src/ui/create_controls.cpp
  src/ui/drawing.cpp
  src/ui/format.cpp
  src/ui/items.cpp
  src/ui/language.cpp
  src/ui/layout.cpp
  src/ui/notifications.cpp
  src/ui/panel.cpp
  src/ui/sale_options.cpp
  src/ui/sections.cpp
  src/ui/spawn_options.cpp
  src/ui/status.cpp
  src/ui/table_info.cpp
  src/ui/theme.cpp
  src/ui/trading.cpp
  src/ui/vehicle_table.cpp
  src/ui/window.cpp
  src/ui/zone_lists.cpp
  src/unreal/ue.cpp
  res/core.rc)

add_library(CDSTrainerCore SHARED ${CORE_SOURCES})
target_link_libraries(CDSTrainerCore PRIVATE user32 gdi32)

add_library(CDSTrainerLoader SHARED src/loader/loader.cpp)
target_link_libraries(CDSTrainerLoader PRIVATE user32)

add_executable(CDSTrainer WIN32 src/loader/injector.cpp)
# It throws nothing; without the exception runtime the EXE is only a third of the size.
target_compile_options(CDSTrainer PRIVATE -fno-exceptions)
target_compile_definitions(CDSTrainer PRIVATE _WIN32_WINNT=0x0A00)
target_link_options(CDSTrainer PRIVATE -municode)
target_link_libraries(CDSTrainer PRIVATE user32)

if(CDS_BUILD_DEMO)
  # The real window with invented vehicles instead of the ones from the game
  set(DEMO_SOURCES ${CORE_SOURCES})
  list(REMOVE_ITEM DEMO_SOURCES src/game/snapshot.cpp)
  add_executable(CDSTrainerDemo demo/demo.cpp demo/demo_snapshot.cpp ${DEMO_SOURCES})
  target_compile_options(CDSTrainerDemo PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_SOURCE_DIR}/demo/offscreen.h>)
  target_link_options(CDSTrainerDemo PRIVATE -municode)
  target_link_libraries(CDSTrainerDemo PRIVATE user32 gdi32)
endif()

if(CDS_BUILD_TESTS)
  enable_testing()
  set(TEST_SOURCES
    tests/main.cpp
    tests/format_test.cpp
    tests/lang_test.cpp
    tests/png_test.cpp
    tests/sale_queue_test.cpp
    tests/settings_test.cpp
    tests/unreal_test.cpp)
  add_executable(CDSTrainerTests ${TEST_SOURCES} $<TARGET_OBJECTS:CDSTrainerCore>)
  target_link_libraries(CDSTrainerTests PRIVATE user32 gdi32 gdiplus shlwapi)
  foreach(group format lang png queue settings unreal)
    add_test(NAME ${group} COMMAND CDSTrainerTests ${group})
  endforeach()
endif()

# Target "tidy": static analysis with clang-tidy. Clang needs the headers of MinGW.
find_program(CLANG_TIDY clang-tidy HINTS "$ENV{ProgramFiles}/LLVM/bin")
if(CLANG_TIDY)
  cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH MINGW_DIR)
  cmake_path(GET MINGW_DIR PARENT_PATH MINGW_DIR)
  set(TIDY_SOURCES ${CORE_SOURCES} src/loader/loader.cpp src/loader/injector.cpp)
  list(REMOVE_ITEM TIDY_SOURCES res/core.rc)
  if(CDS_BUILD_DEMO)
    list(APPEND TIDY_SOURCES demo/demo.cpp demo/demo_snapshot.cpp)
  endif()
  if(CDS_BUILD_TESTS)
    list(APPEND TIDY_SOURCES ${TEST_SOURCES})
  endif()
  set(TIDY_RUNS)
  foreach(source ${TIDY_SOURCES})
    # The output is never created, so each run checks every file.
    add_custom_command(OUTPUT tidy/${source}
      COMMAND ${CLANG_TIDY} -p ${CMAKE_BINARY_DIR} --quiet --extra-arg=--target=x86_64-w64-mingw32
              --extra-arg=--sysroot=${MINGW_DIR} ${CMAKE_SOURCE_DIR}/${source}
      COMMENT "Checking ${source}")
    set_source_files_properties(${CMAKE_BINARY_DIR}/tidy/${source} PROPERTIES SYMBOLIC TRUE)
    list(APPEND TIDY_RUNS tidy/${source})
  endforeach()
  add_custom_target(tidy DEPENDS ${TIDY_RUNS})
endif()
