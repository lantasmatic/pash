file(
    GLOB touch_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

pash_add_plugin(
    touch
    SOURCES
        ${touch_sources}
)
