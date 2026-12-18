cmake_minimum_required(VERSION 3.16)
project(mini_rts LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL2 QUIET)
if(NOT SDL2_FOUND)
  include(FetchContent)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    SDL2
    URL https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(SDL2)
endif()

add_executable(mini_rts
  src/main.cpp
  src/sim/Game.cpp
  src/sim/Map.cpp
  src/sim/Pathfinding.cpp
  src/sim/Collision.cpp
  src/sim/Economy.cpp
  src/sim/Combat.cpp
  src/sim/AI.cpp
  src/ui/Audio.cpp
  src/ui/Input.cpp
  src/ui/Renderer.cpp
  src/ui/Font.cpp
)

target_include_directories(mini_rts PRIVATE src)
target_compile_features(mini_rts PRIVATE cxx_std_17)

target_link_libraries(mini_rts PRIVATE
  $<TARGET_NAME_IF_EXISTS:SDL2::SDL2main>
  SDL2::SDL2
)

if(WIN32)
  add_custom_command(TARGET mini_rts POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:SDL2::SDL2>
      $<TARGET_FILE_DIR:mini_rts>
  )
endif()