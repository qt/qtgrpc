# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

# Looks up WrapProtoc with a stub protoc that reports the given version.
macro(find_fake_protoc version_output)
    set(fake_root "${CMAKE_CURRENT_BINARY_DIR}/fake_protoc")
    file(WRITE "${fake_root}/bin/protoc" "#!/bin/sh\necho '${version_output}'\n")
    file(CHMOD "${fake_root}/bin/protoc" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

    set(CMAKE_DISABLE_FIND_PACKAGE_protobuf TRUE)
    set(CMAKE_DISABLE_FIND_PACKAGE_Protobuf TRUE)
    set(WrapProtoc_ROOT "${fake_root}")
    # vcpkg's toolchain adds its tree to CMAKE_FIND_ROOT_PATH, which is searched before
    # WrapProtoc_ROOT and holds a real protoc.
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    find_package(Qt6 REQUIRED COMPONENTS Core)
    find_package(WrapProtoc 3.2)
endmacro()
