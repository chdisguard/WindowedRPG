cmake_minimum_required(VERSION 3.20)
project(WindowedRPG LANGUAGES CXX)

add_executable(WindowedRPG WIN32
    src/Main.cpp
    src/Display.cpp
    src/SoundManager.cpp
    src/Interface.cpp
    src/InterfaceDraw.cpp
    src/Islands.cpp
    src/Atlas.cpp
    src/Quest.cpp
    src/Ascension.cpp
    src/Combat.cpp
    src/Progress.cpp
    src/Floor.cpp
    src/GameWindow.cpp
    src/Scene.cpp
    src/World.cpp
    src/Telekinesis.cpp
    src/Ferry.cpp
    src/FloatingWindow.cpp
    src/Sprite.cpp
)
target_compile_features(WindowedRPG PRIVATE cxx_std_20)
target_compile_definitions(WindowedRPG PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(WindowedRPG PRIVATE gdiplus gdi32 user32 winmm)
if(MSVC)
    target_compile_options(WindowedRPG PRIVATE /W4 /utf-8)
endif()

add_custom_target(WindowedAssets
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/Sprites $<TARGET_FILE_DIR:WindowedRPG>/Sprites
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/Sounds $<TARGET_FILE_DIR:WindowedRPG>/Sounds
    VERBATIM
)
add_dependencies(WindowedRPG WindowedAssets)
