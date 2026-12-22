# SPDX-License-Identifier: GPL-3.0-or-later
qt_add_executable(satip-cli main.cpp commands.h discover.cpp scan.cpp si.cpp tune.cpp)
target_link_libraries(satip-cli PRIVATE satip::satip)
set_target_properties(satip-cli PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
install(TARGETS satip-cli RUNTIME DESTINATION bin)
