file(
    GLOB ls_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

pash_add_plugin(
    ls
    SOURCES
        ${ls_sources}
)
