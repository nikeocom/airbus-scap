enable_testing()

add_executable(scap_tests
    ScapCoreTests.cpp
    TestFramework.cpp
)

target_link_libraries(scap_tests
    PRIVATE
        scap_core
)

target_compile_definitions(scap_tests
    PRIVATE
        PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

add_test(NAME scap_tests COMMAND scap_tests)
