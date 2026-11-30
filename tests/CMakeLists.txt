add_executable(serial_log_tests
    serial_log_tests.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/release_update.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/serial_tab_page.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/serial_tab_page.h
    ${CMAKE_SOURCE_DIR}/src/gui/qml/tab_page.h
)

target_include_directories(serial_log_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/gui/qml
    ${SPDLOG_INCLUDE_DIR}
)

target_link_libraries(serial_log_tests PRIVATE
    serialmonitor_core
    Qt6::Core
    Qt6::Gui
    Qt6::SerialPort
    Qt6::Test
)

add_test(NAME serial_log_tests COMMAND serial_log_tests)

add_executable(cli_ipc_tests cli_ipc_tests.cpp)
target_include_directories(cli_ipc_tests PRIVATE ${CMAKE_SOURCE_DIR}/src/core)
target_link_libraries(cli_ipc_tests PRIVATE
    serialmonitor_core
    Qt6::Core
    Qt6::Network
    Qt6::Test
)
target_compile_definitions(cli_ipc_tests PRIVATE
    SERIAL_MONITOR_CLI_PATH="$<TARGET_FILE:serial-monitor-cli>"
)
add_dependencies(cli_ipc_tests serial-monitor-cli)
add_test(NAME cli_ipc_tests COMMAND cli_ipc_tests)
