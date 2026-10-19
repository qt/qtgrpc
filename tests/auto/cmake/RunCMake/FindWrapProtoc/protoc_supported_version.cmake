# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

include(fake_protoc.cmake)
# protoc 22 and newer omit the major version from --version.
find_fake_protoc("libprotoc 33.4")

if(NOT WrapProtoc_FOUND OR NOT TARGET WrapProtoc::WrapProtoc)
    message(FATAL_ERROR "protoc 33.4 was rejected.")
endif()
