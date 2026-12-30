# SPDX-License-Identifier: GPL-3.0-or-later
function(classic_video_patch stage)
    set(patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/video.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch}")
    execute_process(COMMAND "${PATCH_EXECUTABLE}" -s -p1 --batch --forward -i "${patch}"
        WORKING_DIRECTORY "${stage}" COMMAND_ERROR_IS_FATAL ANY)
endfunction()

function(classic_video_sources)
    target_sources(weststar_sdl PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/video.c"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/events.c")
endfunction()
