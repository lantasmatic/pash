if(WIN32)
    set(algo_platform_sources src/windows/PagesWindows.cpp)
else()
    set(algo_platform_sources src/posix/PagesPosix.cpp)
endif()

pash_add_library(
    algo STATIC
    SOURCES
        include/pash/algo/Aead.h
        include/pash/algo/Kdf.h
        include/pash/algo/Key.h
        include/pash/algo/Random.h
        include/pash/algo/SecureBuffer.h
        include/pash/algo/SecureString.h
        include/pash/algo/Wipe.h
        include/pash/algo/detail/Pages.h
        src/Aead.cpp
        src/Internal.h
        src/Kdf.cpp
        src/Key.cpp
        src/Random.cpp
        src/SecureBuffer.cpp
        src/SecureString.cpp
        src/Wipe.cpp
        ${algo_platform_sources}
    PRIVATE_DEPS
        monocypher::monocypher
        $<$<PLATFORM_ID:Windows>:bcrypt>
)
