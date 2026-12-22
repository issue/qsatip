# SPDX-License-Identifier: GPL-3.0-or-later
include(GenerateExportHeader)

add_library(satip
    include/satip/discovery.h
    include/satip/error.h
    include/satip/m3u.h
    include/satip/rtsp.h
    include/satip/serverdescription.h
    include/satip/signalstatus.h
    include/satip/ssdp.h
    include/satip/tunerequest.h
    include/satip/version.h
    src/discovery.cpp
    src/error.cpp
    src/logging.cpp
    src/logging.h
    src/m3u.cpp
    src/rtsp.cpp
    src/serverdescription.cpp
    src/serverregistry.cpp
    src/serverregistry.h
    src/signalstatus.cpp
    src/ssdp.cpp
    src/tunerequest.cpp
    src/version.cpp
)
add_library(satip::satip ALIAS satip)

generate_export_header(satip
    BASE_NAME SATIP
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/include/satip/satip_export.h
)

set_target_properties(satip PROPERTIES
    OUTPUT_NAME satip
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(satip PUBLIC SATIP_STATIC_DEFINE)
endif()

target_compile_definitions(satip PRIVATE SATIP_VERSION_STRING="${PROJECT_VERSION}")

target_include_directories(satip
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_BINARY_DIR}/include
    PRIVATE
        src
)

target_link_libraries(satip PUBLIC Qt6::Core Qt6::Network)
