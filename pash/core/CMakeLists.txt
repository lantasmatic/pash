pash_add_library(
    core SHARED
    SOURCES
        include/pash/core/Error.h
        src/Error.cpp
    PRIVATE_DEPS
        pash::algo
        tinyxml2::tinyxml2
)
