# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Core)

# The library the Android app loads: the bridge and its JNI side.
qt_add_library(qsatip_jni SHARED jni.cpp)
target_link_libraries(qsatip_jni PRIVATE qsatip_bridge Qt6::Core)
# Android 15 and later can run with 16 KB memory pages.
target_link_options(qsatip_jni PRIVATE -Wl,-z,max-page-size=16384)
