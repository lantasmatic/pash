if(WIN32)
    set(console_platform_sources src/windows/TerminalWindows.cpp)
else()
    set(console_platform_sources src/posix/TerminalPosix.cpp)
endif()

pash_add_library(
    console SHARED
    SOURCES
        include/pash/console/Console.h
        include/pash/console/Terminal.h
        src/Console.cpp
        ${console_platform_sources}
)
