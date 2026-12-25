# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later

# The player the Android and desktop apps share. Needs a target
# qsatip_ffmpeg that brings FFmpeg's headers and libraries.
add_library(qsatip_player STATIC mp4.cpp mp4.h session.cpp session.h sound.cpp sound.h source.h parts.h)
target_include_directories(qsatip_player PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qsatip_player PUBLIC qsatip_ffmpeg)
target_compile_features(qsatip_player PUBLIC cxx_std_17)
