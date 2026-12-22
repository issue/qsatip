# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

function(satip_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE satip::satip Qt6::Test)
    target_compile_definitions(${name} PRIVATE SATIP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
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
