# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

include(${CMAKE_CURRENT_LIST_DIR}/../RunCMakeTestSetup.cmake)

run_cmake_configure(threads_alias)

if(CMAKE_HOST_UNIX)
    run_cmake_configure(protoc_too_old)
    run_cmake_configure(protoc_supported_version)
endif()
