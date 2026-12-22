# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)

project(qsatip VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SATIP_BUILD_CLI "Build satip-cli" ON)
option(SATIP_BUILD_APP "Build the Qt Quick app" ON)
option(SATIP_BUILD_TESTS "Build the unit tests" ON)
option(SATIP_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network)
qt_standard_project_setup(REQUIRES 6.5)

if(SATIP_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "SATIP_SANITIZE is only supported with GCC and Clang")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra)
endif()

add_subdirectory(lib)

if(SATIP_BUILD_CLI)
    add_subdirectory(cli)
endif()

if(SATIP_BUILD_APP)
    add_subdirectory(app)
endif()

if(SATIP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
