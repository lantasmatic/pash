pash_add_library(
    algo STATIC
    SOURCES
        include/pash/algo/Random.h
        include/pash/algo/Wipe.h
        src/Random.cpp
        src/Wipe.cpp
    PRIVATE_DEPS
        monocypher::monocypher
        $<$<PLATFORM_ID:Windows>:bcrypt>
)
