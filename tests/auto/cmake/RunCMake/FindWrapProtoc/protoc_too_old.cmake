# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

include(fake_protoc.cmake)
find_fake_protoc("libprotoc 3.1.0")

if(WrapProtoc_FOUND OR TARGET WrapProtoc::WrapProtoc)
    message(FATAL_ERROR "protoc 3.1.0 was accepted.")
endif()
