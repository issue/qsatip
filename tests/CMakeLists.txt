# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

function(satip_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE satip::satip Qt6::Test)
    set_target_properties(${name} PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

satip_add_test(tst_version)
