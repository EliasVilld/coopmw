# Keeps the folders of the build machine out of the binaries: the paths that __FILE__ leaves in asserts and log
# messages, the paths of the debug information, and the absolute path of the .pdb that MSVC executables name.
# The folders trimmed are the source and build folders, the CMAKE_PREFIX_PATH entries and, with vcpkg, its
# installed folder; OPENMW_TRIMMED_PATHS adds others (a list of absolute folders).
option(OPENMW_TRIM_BUILD_PATHS "Remove the build machine's folders from the paths written into the binaries" ON)
set(OPENMW_TRIMMED_PATHS "" CACHE STRING "Further folders to remove from the paths written into the binaries")
if (NOT OPENMW_TRIM_BUILD_PATHS)
    return()
endif()

set(_trimmed_paths ${OPENMW_TRIMMED_PATHS} ${CMAKE_PREFIX_PATH} "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}")
if (DEFINED VCPKG_INSTALLED_DIR)
    list(APPEND _trimmed_paths "${VCPKG_INSTALLED_DIR}")
endif()
list(REMOVE_DUPLICATES _trimmed_paths)

if (MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    foreach (_path IN LISTS _trimmed_paths)
        file(TO_NATIVE_PATH "${_path}" _native)
        # No trailing separator: __FILE__ keeps a leading one (\apps\...), and a quoted path cannot end in an escape
        add_compile_options("/d1trimfile:${_native}")
    endforeach()
    add_link_options("$<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:/PDBALTPATH:%_PDB%>")
elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    foreach (_path IN LISTS _trimmed_paths)
        add_compile_options("-ffile-prefix-map=${_path}=.")
    endforeach()
endif()
