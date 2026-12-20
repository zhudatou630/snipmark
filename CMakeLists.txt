# SPDX-FileCopyrightText: 2026 Andy Stewart
# SPDX-FileCopyrightText: 2026 zhudatou630
# SPDX-License-Identifier: GPL-3.0-only

cmake_minimum_required(VERSION 3.21)
project(snipmark VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick)
find_package(LayerShellQt REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols>=1.37)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# The image source protocol references foreign toplevels, so its generated
# code needs that interface too.
set(capture_protocols
    staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml
    staging/ext-image-capture-source/ext-image-capture-source-v1.xml
    staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml
)
foreach(protocol IN LISTS capture_protocols)
    get_filename_component(protocol_name "${protocol}" NAME_WE)
    set(protocol_xml "${WAYLAND_PROTOCOLS_DIR}/${protocol}")
    set(protocol_header "${CMAKE_CURRENT_BINARY_DIR}/${protocol_name}-client-protocol.h")
    set(protocol_code "${CMAKE_CURRENT_BINARY_DIR}/${protocol_name}-protocol.c")
    add_custom_command(
        OUTPUT "${protocol_header}" "${protocol_code}"
        COMMAND "${WAYLAND_SCANNER}" client-header "${protocol_xml}" "${protocol_header}"
        COMMAND "${WAYLAND_SCANNER}" private-code "${protocol_xml}" "${protocol_code}"
        DEPENDS "${protocol_xml}"
        VERBATIM
    )
    list(APPEND protocol_sources "${protocol_header}" "${protocol_code}")
endforeach()

# Capture and editing logic shared by the app and its tests.
add_library(snipmark_core STATIC
    src/capture.cpp src/capture.h
    src/clipboard.cpp src/clipboard.h
    src/instancesocket.cpp src/instancesocket.h
    src/annotation.h src/document.cpp src/document.h
    src/exporter.cpp src/exporter.h
    src/renderer.cpp src/renderer.h
    src/screencapture.cpp src/screencapture.h
    src/scrollstitch.cpp src/scrollstitch.h
    src/theme.cpp src/theme.h
    ${protocol_sources}
)
target_include_directories(snipmark_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(snipmark_core PUBLIC Qt6::Gui PkgConfig::WAYLAND_CLIENT)

set(qml_files
    qml/Overlay.qml qml/AnnotationToolbar.qml qml/ScrollEditor.qml
    qml/SelectionResizeHandle.qml qml/PinOverlay.qml qml/Countdown.qml
)
foreach(file IN LISTS qml_files)
    get_filename_component(name "${file}" NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${name})
endforeach()
# The windows, the QML and the items it uses; a library for the tests.
qt_add_library(snipmark_ui STATIC
    src/app.cpp src/app.h
    src/scrollcapture.cpp src/scrollcapture.h
    src/pinnedimages.cpp src/pinnedimages.h
    src/pinnedwindows.cpp src/pinnedwindows.h
)
qt_add_qml_module(snipmark_ui URI Snipmark VERSION 1.0 QML_FILES ${qml_files}
    SOURCES src/annotationlayer.cpp src/annotationlayer.h)
target_link_libraries(snipmark_ui PUBLIC
    snipmark_core Qt6::Quick LayerShellQt::Interface)

qt_add_executable(snipmark src/main.cpp src/countdown.cpp src/countdown.h)
target_link_libraries(snipmark PRIVATE snipmark_ui snipmark_uiplugin)

include(GNUInstallDirs)
install(TARGETS snipmark RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
    set(offscreen "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=;QT_QUICK_BACKEND=software")

    find_package(Qt6 REQUIRED COMPONENTS Test)

    qt_add_executable(instancesocket-test tests/instancesocket.cpp)
    target_link_libraries(instancesocket-test PRIVATE snipmark_core Qt6::Test)
    add_test(NAME instancesocket COMMAND instancesocket-test)
    set_tests_properties(instancesocket PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")

    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
    foreach(name IN ITEMS app overlay)
        qt_add_executable(${name}-test tests/${name}.cpp)
        target_link_libraries(${name}-test PRIVATE
            snipmark_ui snipmark_uiplugin Qt6::Test Qt6::GuiPrivate)
        add_test(NAME ${name} COMMAND ${name}-test)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "${offscreen}")
    endforeach()

    add_dependencies(app-test snipmark)
    target_compile_definitions(app-test PRIVATE SNIPMARK_BIN="$<TARGET_FILE:snipmark>")

    foreach(name IN ITEMS capture document renderer theme scrollstitch)
        qt_add_executable(${name}-test tests/${name}.cpp)
        target_link_libraries(${name}-test PRIVATE snipmark_core Qt6::Test)
        add_test(NAME ${name} COMMAND ${name}-test)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "${offscreen}")
    endforeach()

    qt_add_executable(screencapture-test tests/screencapture.cpp)
    target_link_libraries(screencapture-test PRIVATE snipmark_core Qt6::Test)
    add_test(NAME screencapture COMMAND screencapture-test)
    set_tests_properties(screencapture PROPERTIES TIMEOUT 30)

    qt_add_executable(pin-test tests/pinnedimages.cpp)
    target_link_libraries(pin-test PRIVATE snipmark_ui Qt6::Test)
    target_compile_definitions(pin-test PRIVATE
        PIN_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/qml/PinOverlay.qml")
    add_test(NAME pins COMMAND pin-test)
    set_tests_properties(pins PROPERTIES ENVIRONMENT "${offscreen}")

    qt_add_executable(countdown-test tests/tst_countdown.cpp src/countdown.cpp src/countdown.h
        src/theme.cpp src/theme.h)
    target_include_directories(countdown-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(countdown-test PRIVATE
        Qt6::Quick Qt6::Test LayerShellQt::Interface PkgConfig::WAYLAND_CLIENT)
    qt_add_resources(countdown-test countdown
        PREFIX /qt/qml/Snipmark BASE qml FILES qml/Countdown.qml)
    add_test(NAME countdown COMMAND countdown-test)
    set_tests_properties(countdown PROPERTIES ENVIRONMENT "${offscreen}" TIMEOUT 15)

    find_program(QML_TEST_RUNNER NAMES qmltestrunner qmltestrunner6
        HINTS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}")
    if(QML_TEST_RUNNER)
        add_test(NAME toolbar COMMAND "${QML_TEST_RUNNER}"
            -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_toolbar.qml")
        set_tests_properties(toolbar PROPERTIES ENVIRONMENT "${offscreen}")
    endif()
endif()
