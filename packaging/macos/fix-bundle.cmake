# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs at install, after macdeployqt. Needs: bundle, search_dirs, identity.

# macdeployqt skips @rpath dependencies of non-Qt libraries (Homebrew's
# brotli, for one): copy them in until nothing is missing.
set(frameworks "${bundle}/Contents/Frameworks")
set(round 0)
while(TRUE)
    file(GLOB libs "${frameworks}/*.dylib")
    set(copied FALSE)
    foreach(lib IN LISTS libs)
        execute_process(COMMAND otool -L "${lib}" OUTPUT_VARIABLE deps)
        string(REGEX MATCHALL "@rpath/[^ \t\n/]+\\.dylib" refs "${deps}")
        foreach(ref IN LISTS refs)
            string(REPLACE "@rpath/" "" name "${ref}")
            if(EXISTS "${frameworks}/${name}")
                continue()
            endif()
            find_file(found_${name} "${name}" PATHS ${search_dirs} NO_DEFAULT_PATH NO_CACHE)
            if(NOT found_${name})
                message(FATAL_ERROR "${name}, needed by ${lib}, not found in ${search_dirs}")
            endif()
            message(STATUS "Adding ${name}")
            file(REAL_PATH "${found_${name}}" real)
            file(COPY_FILE "${real}" "${frameworks}/${name}")
            file(CHMOD "${frameworks}/${name}" PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
            execute_process(COMMAND install_name_tool -id "@rpath/${name}" "${frameworks}/${name}" ERROR_QUIET)
            set(copied TRUE)
        endforeach()
    endforeach()
    math(EXPR round "${round} + 1")
    if(NOT copied OR round GREATER 10)
        break()
    endif()
endwhile()

# What the app never loads: other SQL drivers (one wants /usr/local) and the
# Quick Controls styles besides Fusion.
file(GLOB unused
    "${bundle}/Contents/PlugIns/sqldrivers/libqsqlmimer.dylib"
    "${bundle}/Contents/PlugIns/sqldrivers/libqsqlodbc.dylib"
    "${bundle}/Contents/PlugIns/sqldrivers/libqsqlpsql.dylib")
foreach(style FluentWinUI3 Imagine iOS macOS Material Universal)
    string(TOLOWER ${style} lower)
    file(GLOB plugins "${bundle}/Contents/PlugIns/libqtquickcontrols2${lower}*")
    list(APPEND unused ${plugins} "${bundle}/Contents/Resources/qml/QtQuick/Controls/${style}")
endforeach()
file(REMOVE_RECURSE ${unused})

# Deploying changed the binaries; macOS on Apple Silicon refuses a broken
# signature. "-" signs ad hoc.
execute_process(COMMAND codesign --force --deep --sign "${identity}" "${bundle}" COMMAND_ERROR_IS_FATAL ANY)
