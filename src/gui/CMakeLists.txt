set(GUI_SOURCES
    main.cpp
    ipc_server.cpp
    qml/app_core.cpp
    qml/online_update.cpp
    qml/update_checker.cpp
    qml/release_update.cpp
    qml/serial_tab_page.cpp
    qml/terminal_tab_page.cpp
    qml/terminal/terminal_model.cpp
    qml/terminal/terminal_renderer.cpp
    qml/terminal/terminal_view.cpp
    qml/terminal/glyph_atlas.cpp
)

set(GUI_HEADERS
    ipc_server.h
    qml/tab_page.h
    qml/app_core.h
    qml/online_update.h
    qml/update_checker.h
    qml/serial_tab_page.h
    qml/terminal_tab_page.h
    qml/terminal/terminal_model.h
    qml/terminal/terminal_renderer.h
    qml/terminal/terminal_view.h
    qml/terminal/glyph_atlas.h
)

add_executable(serial-monitor
    ${GUI_SOURCES}
    ${GUI_HEADERS}
    ${CMAKE_CURRENT_SOURCE_DIR}/resources.qrc
)

target_include_directories(serial-monitor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/core/terminal
    ${CMAKE_CURRENT_SOURCE_DIR}/qml
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/terminal
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${SPDLOG_INCLUDE_DIR}
)

target_link_libraries(serial-monitor PRIVATE
    serialmonitor_core
    Qt6::Core
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::SerialPort
    Qt6::Network
    Qt6::OpenGL
)

target_compile_definitions(serial-monitor PRIVATE
    SERIAL_APP_VERSION="${SERIAL_APP_VERSION}"
    SERIAL_UPDATE_REPOSITORY="${SERIAL_UPDATE_REPOSITORY}"
)

if(APPLE)
    # macOS: 构建 .app Bundle
    set_target_properties(serial-monitor PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/resources/macos/Info.plist.in"
    )
    # 安装应用图标
    set_source_files_properties(
        ${CMAKE_SOURCE_DIR}/resources/icons/logo.png
        PROPERTIES MACOSX_PACKAGE_LOCATION "Resources"
    )
    target_sources(serial-monitor PRIVATE
        ${CMAKE_SOURCE_DIR}/resources/icons/logo.png
    )
elseif(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS Concurrent)
    target_sources(serial-monitor PRIVATE qml/screen_sampler.cpp qml/screen_sampler.h)
    target_sources(serial-monitor PRIVATE qml/integrity_check.cpp qml/integrity_check.h)
    target_link_libraries(serial-monitor PRIVATE dwmapi gdi32 bcrypt Qt6::Concurrent)
    set(update_src "${CMAKE_SOURCE_DIR}/deploy")
    set(update_csc "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319/csc.exe")
    if(EXISTS "${update_csc}")
        set(update_exe "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/serial-update.exe")
        file(TO_NATIVE_PATH "${update_exe}" update_output)
        file(TO_NATIVE_PATH "${update_src}" update_path)
        add_custom_command(OUTPUT "${update_exe}"
            COMMAND "${update_csc}" /nologo /target:winexe /optimize+
                "/out:${update_output}" /reference:System.IO.Compression.dll
                /reference:System.IO.Compression.FileSystem.dll /reference:System.Windows.Forms.dll
                "/resource:${update_path}\\update-public.xml,update-public.xml" "${update_path}\\UpdateHelper.cs"
            DEPENDS "${update_src}/UpdateHelper.cs" "${update_src}/update-public.xml"
            VERBATIM)
        add_custom_target(serial-update DEPENDS "${update_exe}")
        add_dependencies(serial-monitor serial-update)
    endif()
    set_target_properties(serial-monitor PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
    target_sources(serial-monitor PRIVATE
        ${CMAKE_SOURCE_DIR}/resources/icons/app.rc
    )
endif()
