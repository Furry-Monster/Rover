rover_glob_sources(_viewport_sources "${CMAKE_CURRENT_SOURCE_DIR}")
rover_add_library(rover_editor_viewport
    SOURCES ${_viewport_sources}
    PUBLIC_DEPS Rover::Core
    PRIVATE_DEPS Rover::Modules
    FOLDER "Rover/Editor")
add_library(Rover::EditorViewport ALIAS rover_editor_viewport)
