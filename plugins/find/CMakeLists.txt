file(
    GLOB find_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

pash_add_plugin(
    find
    SOURCES
        ${find_sources}
)
