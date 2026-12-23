# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

# Tests of library internals include lib/src; that needs the static library.
if(BUILD_SHARED_LIBS)
    message(FATAL_ERROR "The tests need a static satip library")
endif()

add_library(satip_testsupport STATIC fakeserver.cpp fakeserver.h testutil.h)
target_link_libraries(satip_testsupport PUBLIC satip::satip Qt6::Network Qt6::Test)
target_include_directories(satip_testsupport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/lib/src)
target_compile_definitions(satip_testsupport PUBLIC SATIP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

function(satip_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE satip_testsupport)
    set_target_properties(${name} PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

satip_add_test(tst_version)
satip_add_test(tst_tunerequest)
satip_add_test(tst_ssdp)
satip_add_test(tst_description)
satip_add_test(tst_rtsp)
satip_add_test(tst_signalstatus)
satip_add_test(tst_m3u)
satip_add_test(tst_robustness)
satip_add_test(tst_serverregistry)
satip_add_test(tst_discovery)
satip_add_test(tst_rtp)
satip_add_test(tst_stream)
satip_add_test(tst_transports)
satip_add_test(tst_si)
satip_add_test(tst_scanner)
satip_add_test(tst_teletext)

# The app's channel list logic, without the GUI.
if(TARGET qsatip)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Qml Sql)
    qt_add_executable(tst_channelstore tst_channelstore.cpp
        ${PROJECT_SOURCE_DIR}/app/src/channelstore.cpp ${PROJECT_SOURCE_DIR}/app/src/channelstore.h
        ${PROJECT_SOURCE_DIR}/app/src/channelmodel.cpp ${PROJECT_SOURCE_DIR}/app/src/channelmodel.h
        ${PROJECT_SOURCE_DIR}/app/src/epgstore.cpp ${PROJECT_SOURCE_DIR}/app/src/epgstore.h
        ${PROJECT_SOURCE_DIR}/app/src/epgupdater.cpp ${PROJECT_SOURCE_DIR}/app/src/epgupdater.h
        ${PROJECT_SOURCE_DIR}/app/src/logos.cpp ${PROJECT_SOURCE_DIR}/app/src/logos.h)
    target_include_directories(tst_channelstore PRIVATE ${PROJECT_SOURCE_DIR}/app/src)
    target_link_libraries(tst_channelstore PRIVATE satip_testsupport Qt6::Qml Qt6::Sql)
    set_target_properties(tst_channelstore PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
    add_test(NAME tst_channelstore COMMAND tst_channelstore)

    qt_add_executable(tst_recording tst_recording.cpp
        ${PROJECT_SOURCE_DIR}/app/src/streambroker.cpp ${PROJECT_SOURCE_DIR}/app/src/streambroker.h
        ${PROJECT_SOURCE_DIR}/app/src/recorder.cpp ${PROJECT_SOURCE_DIR}/app/src/recorder.h)
    target_include_directories(tst_recording PRIVATE ${PROJECT_SOURCE_DIR}/app/src)
    target_link_libraries(tst_recording PRIVATE satip_testsupport)
    set_target_properties(tst_recording PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
    add_test(NAME tst_recording COMMAND tst_recording)
endif()
