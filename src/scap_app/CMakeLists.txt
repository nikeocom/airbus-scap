# The web frontend (web/index.html + web/app.js) talks to a WebAssembly build
# of scap_core through the C API in scap/CApi.h. It only makes sense under an
# Emscripten toolchain; a native configure just skips it (use scap_cli/tests
# to exercise the engine natively).
if(EMSCRIPTEN)
    add_executable(scap_app main.cpp)

    target_link_libraries(scap_app PRIVATE scap_core)

    set(SCAP_APP_EXPORTED_FUNCTIONS "['_scap_run_json','_scap_parse_input_json','_scap_free','_malloc','_free']")
    set(SCAP_APP_EXPORTED_RUNTIME_METHODS "['ccall','cwrap','FS','UTF8ToString']")

    target_link_options(scap_app PRIVATE
        "SHELL:-s EXPORTED_FUNCTIONS=${SCAP_APP_EXPORTED_FUNCTIONS}"
        "SHELL:-s EXPORTED_RUNTIME_METHODS=${SCAP_APP_EXPORTED_RUNTIME_METHODS}"
        "SHELL:-s ALLOW_MEMORY_GROWTH=1"
        "SHELL:-s FORCE_FILESYSTEM=1"
        "SHELL:-s MODULARIZE=1"
        "SHELL:-s EXPORT_NAME=createScapModule"
        "SHELL:-s ENVIRONMENT=web,node"
    )

    set_target_properties(scap_app PROPERTIES
        OUTPUT_NAME "scap_app"
        SUFFIX ".js"
    )

    set(SCAP_WEB_DIR "${CMAKE_SOURCE_DIR}/web")
    add_custom_command(TARGET scap_app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SCAP_WEB_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:scap_app>/scap_app.js"
            "${SCAP_WEB_DIR}/scap_app.js"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:scap_app>/scap_app.wasm"
            "${SCAP_WEB_DIR}/scap_app.wasm"
        COMMENT "Copying WebAssembly module into web/"
    )
else()
    message(STATUS "scap_app: skipped (configure with an Emscripten toolchain, e.g. emcmake cmake, to build the WebAssembly frontend)")
endif()
