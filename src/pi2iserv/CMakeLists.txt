file(GLOB PI2ISERV_SOURCES CONFIGURE_DEPENDS "*.c")

add_executable(pi2iserv ${PI2ISERV_SOURCES})
add_executable(Pi2iServ::App ALIAS pi2iserv)

target_include_directories(pi2iserv PRIVATE
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
)

add_subdirectory(core)
add_subdirectory(db)
add_subdirectory(commands)

target_link_libraries(pi2iserv PRIVATE
    Pi2iServ::core
    Pi2iServ::db
    Pi2iServ::commands
    Shared::Lib
    PkgConfig::SODIUM
)
