# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Sql)

# The core with plain C++ types, for the iOS and Android apps.
qt_add_library(qsatip_bridge STATIC QSatipBridge.cpp QSatipBridge.h)
target_include_directories(qsatip_bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qsatip_bridge PUBLIC qsatip_core)
