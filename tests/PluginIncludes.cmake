# Check built-ins, test plugins and all bundled plugins, including those omitted by PASH_PLUGINS.
# This enforces that all plugins use the unified SDK header instead of including individual component headers.
foreach(directory IN ITEMS
        "${CMAKE_CURRENT_LIST_DIR}/../pash/shell/src/builtins"
        "${CMAKE_CURRENT_LIST_DIR}/../plugins"
        "${CMAKE_CURRENT_LIST_DIR}/plugins")
    file(GLOB_RECURSE sources "${directory}/*.cpp" "${directory}/*.h")
    foreach(source IN LISTS sources)
        file(STRINGS "${source}" includes REGEX "^[ \t]*#[ \t]*include[ \t]*[<\"](pash|cloader)/")
        foreach(line IN LISTS includes)
            if(NOT line MATCHES "^[ \t]*#[ \t]*include[ \t]*<pash/sdk/sdk[.]h>")
                message(SEND_ERROR "${source} uses ${line}. Include <pash/sdk/sdk.h> instead.")
            endif()
        endforeach()
    endforeach()
endforeach()
