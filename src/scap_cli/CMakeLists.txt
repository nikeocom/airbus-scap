add_executable(scap_cli
    main.cpp
)

target_link_libraries(scap_cli
    PRIVATE
        scap_core
)
