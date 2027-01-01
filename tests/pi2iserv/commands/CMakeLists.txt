set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/tests/pi2iserv/commands")

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "*.test.c")

foreach(TEST_SOURCE ${TEST_SOURCES})
    get_filename_component(TEST_BASENAME ${TEST_SOURCE} NAME_WE)
    set(TEST_NAME test_pi2iserv_${TEST_BASENAME})
    add_executable(${TEST_NAME} ${TEST_SOURCE})
    target_compile_definitions(${TEST_NAME} PRIVATE PI2ISERV_MIGRATIONS_DIR="${PROJECT_SOURCE_DIR}/sql/migrations")
    target_link_libraries(${TEST_NAME} PRIVATE unity Pi2iServ::commands Pi2iServ::core Pi2iServ::db Shared::Lib)
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
endforeach()
