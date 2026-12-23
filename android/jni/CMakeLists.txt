# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Sql)

# The library the Android app loads: the core, the bridge and its JNI side.
qt_add_library(qsatip_jni SHARED
    jni.cpp
    ${PROJECT_SOURCE_DIR}/ios/Bridge/QSatipBridge.cpp
    ${PROJECT_SOURCE_DIR}/ios/Bridge/QSatipBridge.h
)
target_include_directories(qsatip_jni PRIVATE ${PROJECT_SOURCE_DIR}/ios/Bridge)
target_link_libraries(qsatip_jni PRIVATE qsatip_core Qt6::Core Qt6::Network Qt6::Sql)
