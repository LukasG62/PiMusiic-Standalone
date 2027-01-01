file(GLOB PI2ISERV_DB_SOURCES CONFIGURE_DEPENDS "*.c")

add_library(pi2iserv_db STATIC ${PI2ISERV_DB_SOURCES})
add_library(Pi2iServ::db ALIAS pi2iserv_db)

target_include_directories(pi2iserv_db PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
)

target_link_libraries(pi2iserv_db
    PUBLIC
        Shared::Lib
    PRIVATE
        PkgConfig::SQLITE3
        Threads::Threads
)
