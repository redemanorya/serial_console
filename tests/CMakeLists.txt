add_library(serial_tab_test_support STATIC
    ${CMAKE_SOURCE_DIR}/src/gui/qml/serial_tab_page.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/serial_tab_page.h
    ${CMAKE_SOURCE_DIR}/src/gui/qml/tab_page.h
)

target_include_directories(serial_tab_test_support PUBLIC
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/gui/qml
    ${SPDLOG_INCLUDE_DIR}
)

target_link_libraries(serial_tab_test_support PUBLIC
    serialmonitor_core
    Qt6::Core
    Qt6::Gui
    Qt6::SerialPort
)

add_executable(serial_log_tests
    serial_log_tests.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/release_update.cpp
)
target_link_libraries(serial_log_tests PRIVATE serial_tab_test_support Qt6::Test)
add_test(NAME serial_log_tests COMMAND serial_log_tests)

add_executable(update_tests
    update_tests.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/release_update.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/update_checker.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/qml/online_update.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/resources.qrc
)
target_include_directories(update_tests PRIVATE ${CMAKE_SOURCE_DIR}/src/gui/qml)
target_compile_definitions(update_tests PRIVATE
    SERIAL_UPDATE_REPOSITORY="owner/project"
    GENERATOR_SCRIPT="${CMAKE_SOURCE_DIR}/deploy/write-update-manifest.ps1"
)
target_link_libraries(update_tests PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::Test)
add_test(NAME update_tests COMMAND update_tests -o -,txt)
set_tests_properties(update_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1"
)

add_executable(bluetooth_ui_tests
    bluetooth_ui_tests.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/resources.qrc
)
target_link_libraries(bluetooth_ui_tests PRIVATE
    serial_tab_test_support Qt6::Quick Qt6::QuickControls2 Qt6::Test)
add_test(NAME bluetooth_ui_tests COMMAND bluetooth_ui_tests -o -,txt)
set_tests_properties(bluetooth_ui_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1"
)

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

add_executable(connection_wizard_tests
    connection_wizard_tests.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/resources.qrc
)
target_link_libraries(connection_wizard_tests PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
add_test(NAME connection_wizard_tests COMMAND connection_wizard_tests -o -,txt)
set_tests_properties(connection_wizard_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1"
)

if(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS Concurrent)
    target_sources(update_tests PRIVATE ${CMAKE_SOURCE_DIR}/src/gui/qml/integrity_check.cpp)
    target_link_libraries(update_tests PRIVATE Qt6::Concurrent bcrypt)
    add_executable(screen_sampler_tests
        screen_sampler_tests.cpp
        ${CMAKE_SOURCE_DIR}/src/gui/qml/screen_sampler.cpp
        ${CMAKE_SOURCE_DIR}/src/gui/resources.qrc
    )
    target_include_directories(screen_sampler_tests PRIVATE ${CMAKE_SOURCE_DIR}/src/gui/qml)
    target_link_libraries(screen_sampler_tests PRIVATE
        Qt6::Quick Qt6::QuickControls2 Qt6::Concurrent Qt6::Test gdi32)
    add_test(NAME screen_sampler_tests COMMAND screen_sampler_tests -o -,txt)
    set_tests_properties(screen_sampler_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1"
    )
endif()
