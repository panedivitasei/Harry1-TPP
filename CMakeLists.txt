cmake_minimum_required(VERSION 3.20)
project(LHP1-TPP CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "LEGO Harry Potter Collection is a 64-bit game, configure with -A x64")
endif()

add_library(dinput8 SHARED
  src/main.cpp
  src/hook.cpp
  src/atlas.cpp
  src/input.cpp
  src/keybinds.cpp
  src/options.cpp
  src/cutscene.cpp
  src/held_object.cpp
  src/spell_wheel.cpp
  src/orbit_camera.cpp
  src/dinput8.def)

target_compile_features(dinput8 PRIVATE cxx_std_17)
target_compile_definitions(dinput8 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(dinput8 PRIVATE dxguid xinput)
set_target_properties(dinput8 PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_custom_command(TARGET dinput8 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/LegoHarry1.ini $<TARGET_FILE_DIR:dinput8>)
