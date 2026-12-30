cmake_minimum_required(VERSION 3.20)
project(XenoterraEngine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use local raylib instead of FetchContent for portability
add_subdirectory(raylib-5.5)

add_executable(XenoterraEngine
    main.cpp
    src/systems/game.cpp
    src/systems/terrain.cpp
    src/systems/sky.cpp
    src/systems/sunlight.cpp
    src/systems/godrays.cpp
    src/systems/texture.cpp
    src/systems/inventory.cpp
    src/systems/crafting.cpp
    src/systems/account.cpp
    src/systems/json.cpp
    src/systems/net.cpp
    src/systems/multiplayer.cpp
    src/systems/settings.cpp
    src/systems/input.cpp
    src/systems/audio.cpp
    src/systems/collision.cpp
    src/systems/movement.cpp
    src/systems/camera.cpp
    src/systems/gravity.cpp
    src/ui/main_menu.cpp
    src/ui/pause_menu.cpp
    src/ui/inventory.cpp
    src/ui/selected_item.cpp
    src/ui/stamina.cpp
    src/ui/map.cpp
    src/ui/crafting.cpp
    src/ui/account_panel.cpp
    src/ui/multiplayer_ui.cpp
    src/ui/settings_ui.cpp
)

target_link_libraries(XenoterraEngine PRIVATE raylib winhttp ws2_32)

# Copy the textures and sounds folders next to the executable so the game finds
# its assets at runtime without needing the working directory to be set.
add_custom_command(TARGET XenoterraEngine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/src/textures"
        "$<TARGET_FILE_DIR:XenoterraEngine>/textures"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/sounds"
        "$<TARGET_FILE_DIR:XenoterraEngine>/sounds"
)


