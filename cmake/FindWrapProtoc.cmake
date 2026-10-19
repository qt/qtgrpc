# Copyright (C) 2022 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

if(TARGET WrapProtoc::WrapProtoc)
    set(WrapProtoc_FOUND TRUE)
    return()
endif()

set(WrapProtoc_FOUND FALSE)

set(__WrapProtoc_find_package_args "")
if(${CMAKE_FIND_PACKAGE_NAME}_FIND_QUIETLY)
    list(APPEND __WrapProtoc_find_package_args QUIET)
endif()

if(NOT CMAKE_CROSSCOMPILING)
    if(NOT TARGET Threads::Threads)
        find_package(Threads ${__WrapProtoc_find_package_args})
    endif()
    if(TARGET Threads::Threads)
        qt_internal_disable_find_package_global_promotion(Threads::Threads)
    endif()

    # Protobuf can be represented in the system by both modern CONFIG and old style MODULE provided
    # by CMake. The use of MODULE with new versions of protoc in PATH causes issues, so CONFIG
    # should be preferred, but we still need to support MODULE. CMAKE_FIND_PACKAGE_PREFER_CONFIG
    # gives this possibility.
    set(__WrapProtoc_CMAKE_FIND_PACKAGE_PREFER_CONFIG_save ${CMAKE_FIND_PACKAGE_PREFER_CONFIG})
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
    # Pass no version: protobuf's package version file rejects requests for another major
    # version. The version of protoc is checked below.
    find_package(protobuf NAMES protobuf Protobuf ${__WrapProtoc_find_package_args})
    if(NOT protobuf_FOUND)
        find_package(Protobuf ${__WrapProtoc_find_package_args})
    endif()
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ${__WrapProtoc_CMAKE_FIND_PACKAGE_PREFER_CONFIG_save})
    unset(__WrapProtoc_CMAKE_FIND_PACKAGE_PREFER_CONFIG_save)

    if((protobuf_FOUND OR Protobuf_FOUND) AND TARGET protobuf::protoc)
        get_target_property(__WrapProtoc_is_protoc_imported protobuf::protoc IMPORTED)
        if(__WrapProtoc_is_protoc_imported)
            foreach(config IN ITEMS _RELWITHDEBINFO "" _RELEASE _MINSIZEREL _DEBUG)
                get_target_property(__WrapProtoc_protoc_imported_location protobuf::protoc
                    IMPORTED_LOCATION${config})
                if(__WrapProtoc_protoc_imported_location)
                    break()
                endif()
            endforeach()
        endif()
    endif()
endif()

if(NOT __WrapProtoc_protoc_imported_location)
    set(__WrapProtoc_find_program_args "")
    if(CMAKE_CROSSCOMPILING)
        set(__WrapProtoc_extra_prefix_paths "${QT_ADDITIONAL_HOST_PACKAGES_PREFIX_PATH}")
        # In cross-compile builds CMAKE_PREFIX_PATH and CMAKE_FIND_ROOT_PATH
        # conventionally hold target prefixes and root paths; suppress all of
        # them so that a target's bin/protoc cannot be picked as the host
        # protoc. NO_CMAKE_FIND_ROOT_PATH disables root-path re-rooting so
        # HINTS and system PATH are searched directly (un-rooted), which is
        # exactly what we want for a host-side tool.
        list(APPEND __WrapProtoc_find_program_args
            NO_CMAKE_PATH
            NO_CMAKE_ENVIRONMENT_PATH
            NO_CMAKE_FIND_ROOT_PATH
        )
    endif()
    find_program(__WrapProtoc_protoc_imported_location
        NAMES protoc protoc.exe
        HINTS "${__WrapProtoc_extra_prefix_paths}" "$ENV{Protobuf_ROOT}"
        PATH_SUFFIXES bin
        ${__WrapProtoc_find_program_args}
    )
endif()

set(__WrapProtoc_version_too_old FALSE)
if(__WrapProtoc_protoc_imported_location AND WrapProtoc_FIND_VERSION)
    if(NOT __WrapProtoc_protoc_imported_location STREQUAL __WrapProtoc_cached_protoc_location)
        # Ask protoc itself, the protobuf package found above may be absent or belong to the target.
        execute_process(COMMAND "${__WrapProtoc_protoc_imported_location}" --version
            OUTPUT_VARIABLE __WrapProtoc_version_output
            ERROR_QUIET
        )
        set(__WrapProtoc_protoc_version "")
        if(__WrapProtoc_version_output MATCHES "libprotoc ([0-9.]+)")
            set(__WrapProtoc_protoc_version "${CMAKE_MATCH_1}")
        endif()
        set(__WrapProtoc_cached_protoc_location "${__WrapProtoc_protoc_imported_location}"
            CACHE INTERNAL "")
        set(__WrapProtoc_cached_protoc_version "${__WrapProtoc_protoc_version}" CACHE INTERNAL "")
        unset(__WrapProtoc_version_output)
        unset(__WrapProtoc_protoc_version)
    endif()
    if(__WrapProtoc_cached_protoc_version
            AND __WrapProtoc_cached_protoc_version VERSION_LESS WrapProtoc_FIND_VERSION)
        set(__WrapProtoc_version_too_old TRUE)
        if(NOT WrapProtoc_FIND_QUIETLY)
            message(WARNING "At least version ${WrapProtoc_FIND_VERSION} of 'protoc' is required,"
                " but version ${__WrapProtoc_cached_protoc_version} was found at"
                " ${__WrapProtoc_protoc_imported_location}")
        endif()
    endif()
endif()

if(__WrapProtoc_protoc_imported_location AND NOT __WrapProtoc_version_too_old)
    add_executable(WrapProtoc::WrapProtoc IMPORTED)
    if(protobuf_VERSION)
        set(__WrapProtoc_version_var protobuf_VERSION)
    else()
        set(__WrapProtoc_version_var Protobuf_VERSION)
    endif()
    set_target_properties(WrapProtoc::WrapProtoc PROPERTIES
        IMPORTED_LOCATION "${__WrapProtoc_protoc_imported_location}"
        _qt_internal_protobuf_version "${${__WrapProtoc_version_var}}"
    )
    unset(__WrapProtoc_version_var)
    set(WrapProtoc_FOUND TRUE)
endif()

if(NOT WrapProtoc_FOUND AND NOT __WrapProtoc_version_too_old)
    if(NOT WrapProtoc_FIND_QUIETLY)
        message(WARNING "'protoc' executable is not found. Install protobuf using this"
            " instruction https://protobuf.dev/installation/ and"
            " make sure 'protoc' executable is in PATH.")
    endif()
endif()

unset(__WrapProtoc_protoc_imported_location)
unset(__WrapProtoc_find_package_args)
unset(__WrapProtoc_version_too_old)
