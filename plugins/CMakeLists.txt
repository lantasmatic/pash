# Every subdirectory with a CMakeLists.txt is a plugin providing one command
# (ARCHITECTURE.md §12.2). PASH_PLUGINS selects which ones are built:
#   -DPASH_PLUGINS=all          every plugin (default)
#   -DPASH_PLUGINS="ls;cat;git" only these
#   -DPASH_PLUGINS=""           none (pash still runs with its built-ins)

file(GLOB plugin_candidates LIST_DIRECTORIES true RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/*")
set(available_plugins)
foreach(candidate IN LISTS plugin_candidates)
    if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${candidate}" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${candidate}/CMakeLists.txt")
        list(APPEND available_plugins "${candidate}")
    endif()
endforeach()
list(SORT available_plugins)

if(PASH_PLUGINS STREQUAL "all")
    set(selected_plugins ${available_plugins})
else()
    set(selected_plugins ${PASH_PLUGINS})
    foreach(plugin IN LISTS selected_plugins)
        if(NOT plugin IN_LIST available_plugins)
            message(FATAL_ERROR "Unknown plugin '${plugin}' in PASH_PLUGINS. Available: ${available_plugins}")
        endif()
    endforeach()
endif()

foreach(plugin IN LISTS selected_plugins)
    add_subdirectory("${plugin}")
endforeach()
