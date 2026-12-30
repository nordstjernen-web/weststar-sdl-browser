# SPDX-License-Identifier: GPL-3.0-or-later
# Patch a fresh staging tree, preserving timestamps of unchanged build inputs.
function(classic_copy_tree source destination)
    file(GLOB_RECURSE files LIST_DIRECTORIES FALSE RELATIVE "${source}" "${source}/*")
    foreach(path IN LISTS files)
        get_filename_component(dir "${destination}/${path}" DIRECTORY)
        file(MAKE_DIRECTORY "${dir}")
        file(COPY_FILE "${source}/${path}" "${destination}/${path}" ONLY_IF_DIFFERENT)
    endforeach()
endfunction()
