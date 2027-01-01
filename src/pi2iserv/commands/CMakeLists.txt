file(GLOB PI2ISERV_COMMANDS_SOURCES CONFIGURE_DEPENDS "*.c")

add_library(pi2iserv_commands STATIC ${PI2ISERV_COMMANDS_SOURCES})
add_library(Pi2iServ::commands ALIAS pi2iserv_commands)

target_include_directories(pi2iserv_commands PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
)

target_link_libraries(pi2iserv_commands
    PUBLIC
        Pi2iServ::core
        Pi2iServ::db
        Shared::Lib
    PRIVATE
        PkgConfig::SODIUM
)
