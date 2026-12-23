# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# The plugins' targets are known only where their module is found.
find_package(Qt6 6.5 REQUIRED COMPONENTS Network Sql)
qt_import_plugins(qsatip_bridge INCLUDE Qt6::QSQLiteDriverPlugin Qt6::QSecureTransportBackendPlugin)

# Never built: its link line lists everything the app has to link, for
# build-core.sh to put into one library.
add_executable(qsatip_bridge_deps EXCLUDE_FROM_ALL deps.cpp)
target_link_libraries(qsatip_bridge_deps PRIVATE qsatip_bridge)
