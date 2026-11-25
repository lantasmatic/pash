file(
    GLOB echo_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

pash_add_plugin(
    echo
    SOURCES
        ${echo_sources}
)
