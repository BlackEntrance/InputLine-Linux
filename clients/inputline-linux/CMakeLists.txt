add_executable(inputline-linux
    src/main.cpp
    ${PROJECT_SOURCE_DIR}/host/src/net.cpp
    ${PROJECT_SOURCE_DIR}/host/src/log.cpp
)

target_include_directories(inputline-linux PRIVATE
    ${PROJECT_SOURCE_DIR}/host/src
)

target_link_libraries(inputline-linux PRIVATE
    inputline_core
)

target_compile_options(inputline-linux PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)
