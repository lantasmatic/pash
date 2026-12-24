include_guard(GLOBAL)
include(FetchContent)

# Share only downloaded sources. FetchContent still adds targets to each build tree.
function(pash_shared_content name key)
    FetchContent_Declare(${name} ${ARGN})
    string(TOUPPER "${name}" upper_name)
    set(override "FETCHCONTENT_SOURCE_DIR_${upper_name}")
    if(NOT ${override})
        # Keep the computed path out of CMakeCache.txt so version changes take effect.
        set(${override} "" CACHE PATH "Local source override for ${name}")
        if(NOT key MATCHES "^[a-zA-Z0-9_.+-]+$" OR key MATCHES "^\\.\\.?$")
            message(FATAL_ERROR "Invalid dependency cache key: ${key}")
        endif()
        set(source "${PROJECT_SOURCE_DIR}/build/_deps/${key}")
        file(LOCK "${source}.lock" GUARD FUNCTION)
        if(NOT EXISTS "${source}/.pash-ready")
            if(FETCHCONTENT_FULLY_DISCONNECTED)
                message(FATAL_ERROR "${name} is not cached at ${source}. Populate it online or set ${override}.")
            endif()

            # Start with fresh download stamps after an interrupted fetch or cache removal.
            set(work "${source}.tmp")
            file(REMOVE_RECURSE "${work}")
            FetchContent_Populate(${name}
                SUBBUILD_DIR "${work}/subbuild"
                BINARY_DIR "${work}/build"
                SOURCE_DIR "${source}"
                ${ARGN}
            )
            file(REMOVE_RECURSE "${work}")
            file(TOUCH "${source}/.pash-ready")
        endif()
        set(${override} "${source}")
    endif()
    FetchContent_MakeAvailable(${name})
endfunction()
