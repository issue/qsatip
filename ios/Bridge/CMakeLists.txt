# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# The plugins' targets are known only where their module is found.
find_package(Qt6 6.5 REQUIRED COMPONENTS Network Sql)
qt_import_plugins(qsatip_bridge INCLUDE Qt6::QSQLiteDriverPlugin Qt6::QSecureTransportBackendPlugin)

# The shared player, with the FFmpeg build-core.sh makes.
add_library(qsatip_ffmpeg INTERFACE)
target_include_directories(qsatip_ffmpeg INTERFACE ${QSATIP_IOS_FFMPEG}/include)
foreach(lib avformat avcodec avfilter swscale swresample avutil)
    target_link_libraries(qsatip_ffmpeg INTERFACE ${QSATIP_IOS_FFMPEG}/lib/lib${lib}.a)
endforeach()
target_link_libraries(qsatip_ffmpeg INTERFACE "-framework VideoToolbox" "-framework CoreMedia"
    "-framework CoreVideo" "-framework CoreFoundation")
add_subdirectory(${PROJECT_SOURCE_DIR}/player player)

# Never built: its link line lists everything the app has to link, for
# build-core.sh to put into one library.
add_executable(qsatip_bridge_deps EXCLUDE_FROM_ALL deps.cpp)
target_link_libraries(qsatip_bridge_deps PRIVATE qsatip_bridge qsatip_player)
