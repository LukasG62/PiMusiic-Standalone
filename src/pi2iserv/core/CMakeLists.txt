file(GLOB PI2ISERV_CORE_SOURCES CONFIGURE_DEPENDS "*.c")

add_library(pi2iserv_core STATIC ${PI2ISERV_CORE_SOURCES})
add_library(Pi2iServ::core ALIAS pi2iserv_core)

target_include_directories(pi2iserv_core PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
)

target_link_libraries(pi2iserv_core
    PUBLIC
        Shared::Lib
        Threads::Threads
    PRIVATE
        PkgConfig::SODIUM
)
