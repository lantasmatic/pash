# Optional sanitizers, applied to every target in the tree, vendored ones included, so that
# instrumented and uninstrumented code never meet (ARCHITECTURE.md §13).
#
#   cmake --preset sanitize                         # address;undefined in build/sanitize
#   cmake -B build/x -DPASH_SANITIZERS="address;undefined"
#   cmake -B build/x -DPASH_SANITIZERS=thread
#
# Supported: address, undefined, leak and thread with GCC and Clang; address with MSVC, which
# ignores the others with a warning. thread cannot be combined with address or leak. MemorySanitizer
# is not offered: it needs an instrumented standard library.
#
# Included from the top-level CMakeLists.txt, before any target is created; it works on the
# caller's directory scope.
include_guard(GLOBAL)

set(PASH_SANITIZERS "" CACHE STRING "Sanitizers for every target: a list of address, undefined, leak, thread")

if(PASH_SANITIZERS)
    set(pash_known_sanitizers address undefined leak thread)
    foreach(pash_sanitizer IN LISTS PASH_SANITIZERS)
        if(NOT pash_sanitizer IN_LIST pash_known_sanitizers)
            message(FATAL_ERROR "Unknown sanitizer '${pash_sanitizer}' in PASH_SANITIZERS. Known: ${pash_known_sanitizers}")
        endif()
    endforeach()
    if("thread" IN_LIST PASH_SANITIZERS AND ("address" IN_LIST PASH_SANITIZERS OR "leak" IN_LIST PASH_SANITIZERS))
        message(FATAL_ERROR "PASH_SANITIZERS: 'thread' cannot be combined with 'address' or 'leak'")
    endif()

    if(MSVC)
        # MSVC (and clang-cl) offer AddressSanitizer only.
        set(pash_ignored_sanitizers ${PASH_SANITIZERS})
        list(REMOVE_ITEM pash_ignored_sanitizers address)
        if(pash_ignored_sanitizers)
            message(WARNING "MSVC supports only the 'address' sanitizer; ignoring: ${pash_ignored_sanitizers}")
        endif()
        if("address" IN_LIST PASH_SANITIZERS)
            add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/fsanitize=address>)
            add_link_options(/INCREMENTAL:NO)
            # The runtime checks of Debug builds (/RTC1) cannot be combined with /fsanitize=address.
            foreach(pash_lang IN ITEMS C CXX)
                foreach(pash_config IN ITEMS DEBUG RELWITHDEBINFO)
                    string(REGEX REPLACE "/RTC[1csu]*" "" CMAKE_${pash_lang}_FLAGS_${pash_config}
                                         "${CMAKE_${pash_lang}_FLAGS_${pash_config}}")
                endforeach()
            endforeach()
        endif()
    else()
        list(JOIN PASH_SANITIZERS "," pash_sanitizer_flags)
        add_compile_options(
            "$<$<COMPILE_LANGUAGE:C,CXX>:-fsanitize=${pash_sanitizer_flags}>"
            # Stop at the first report, so a test that triggers one fails.
            $<$<COMPILE_LANGUAGE:C,CXX>:-fno-sanitize-recover=all>
            # Readable stack traces.
            $<$<COMPILE_LANGUAGE:C,CXX>:-fno-omit-frame-pointer>
        )
        add_link_options("-fsanitize=${pash_sanitizer_flags}")

        # Each loadable plugin needs its own ASan cleanup at dlclose (see AsanPlugin.cpp).
        if(PASH_PLATFORM_MACOS AND "address" IN_LIST PASH_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            add_library(pash-asan-plugin OBJECT "${CMAKE_CURRENT_LIST_DIR}/AsanPlugin.cpp")
        endif()
    endif()
endif()
