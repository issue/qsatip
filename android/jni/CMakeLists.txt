# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Core LinguistTools)

# FFmpeg and OpenSSL from android/build-deps.sh.
set(QSATIP_ANDROID_DEPS "" CACHE PATH "Where build-deps.sh installed the libraries for this ABI")
if(NOT QSATIP_ANDROID_DEPS)
    message(FATAL_ERROR "Set QSATIP_ANDROID_DEPS; android/build-core.sh does.")
endif()

# The library the Android app loads: the bridge, its JNI side and the player.
add_library(qsatip_ffmpeg INTERFACE)
target_include_directories(qsatip_ffmpeg INTERFACE ${QSATIP_ANDROID_DEPS}/include)
foreach(lib avformat avcodec avfilter swscale swresample avutil)
    target_link_libraries(qsatip_ffmpeg INTERFACE ${QSATIP_ANDROID_DEPS}/lib/lib${lib}.so)
endforeach()
add_subdirectory(${PROJECT_SOURCE_DIR}/player player)

qt_add_library(qsatip_jni SHARED jni.cpp player.cpp)
# The same file as the desktop app; English needs none.
qt_add_lrelease(TS_FILES ${PROJECT_SOURCE_DIR}/app/i18n/qsatip_de.ts QM_FILES_OUTPUT_VARIABLE qm_files)
qt_add_resources(qsatip_jni translations PREFIX /i18n BASE ${CMAKE_CURRENT_BINARY_DIR} FILES ${qm_files})
target_link_libraries(qsatip_jni PRIVATE qsatip_bridge qsatip_player Qt6::Core aaudio android mediandk)
# Android 15 and later can run with 16 KB memory pages.
target_link_options(qsatip_jni PRIVATE -Wl,-z,max-page-size=16384)
