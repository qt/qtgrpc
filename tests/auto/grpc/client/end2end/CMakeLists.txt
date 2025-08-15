# Copyright (C) 2025 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

if(NOT QT_BUILD_STANDALONE_TESTS AND NOT QT_BUILDING_QT)
    cmake_minimum_required(VERSION 3.16)
    project(tst_grpc_client_end2end LANGUAGES CXX)
    find_package(Qt6BuildInternals REQUIRED COMPONENTS STANDALONE_TEST)
    include("../shared/mockserver/CMakeLists.txt")
endif()

find_package(WrapProtoc)
find_package(WrapgRPCPlugin)

if(NOT TARGET grpc_mock_server OR NOT WrapgRPCPlugin_FOUND OR NOT TARGET WrapProtoc::WrapProtoc)
    message(WARNING "Dependencies of 'tst_grpc_client_end2end' not found. Skipping.")
    return()
endif()

qt_internal_add_test(tst_grpc_client_end2end
    SOURCES
        tst_grpc_client_end2end.cpp
    LIBRARIES
        Qt::Test
        Qt::Core
        Qt::Grpc
        grpc_mock_server
)

set(proto_files
  "${CMAKE_CURRENT_LIST_DIR}/eventhub.proto"
  "${CMAKE_CURRENT_LIST_DIR}/event.proto"
)
set(proto_import "${CMAKE_CURRENT_LIST_DIR}")
set(proto_out_include "${CMAKE_CURRENT_BINARY_DIR}/include")
set(proto_out_server "${proto_out_include}/proto/server")
set(proto_out_client "${proto_out_include}/proto/client")

qt_add_protobuf(tst_grpc_client_end2end
  PROTO_FILES
    ${proto_files}
  OUTPUT_DIRECTORY
    ${proto_out_client}
  EXTRA_NAMESPACE "qt"
)
qt_add_grpc(tst_grpc_client_end2end CLIENT
  PROTO_FILES
    "${CMAKE_CURRENT_LIST_DIR}/eventhub.proto"
  OUTPUT_DIRECTORY
    ${proto_out_client}
  EXTRA_NAMESPACE "qt"
)

get_target_property(protoc_exe_path WrapProtoc::WrapProtoc IMPORTED_LOCATION)
if(NOT protoc_exe_path)
    message(FATAL_ERROR "Could not retrieve the protoc path from WrapProtoc.")
endif()

if(NOT TARGET protobuf::protoc)
    # protobuf_generate looks for this explicitly
    add_executable(protobuf::protoc IMPORTED)
    set_property(TARGET protobuf::protoc PROPERTY
        IMPORTED_LOCATION "${protoc_exe_path}"
    )
endif()

protobuf_generate(
    PROTOS ${proto_files}
    TARGET tst_grpc_client_end2end
    IMPORT_DIRS ${proto_import}
    PROTOC_OUT_DIR ${proto_out_server}
)
protobuf_generate(
    PROTOS ${proto_files}
    TARGET tst_grpc_client_end2end
    LANGUAGE grpc
    GENERATE_EXTENSIONS .grpc.pb.h .grpc.pb.cc
    PLUGIN "protoc-gen-grpc=\$<TARGET_FILE:WrapgRPC::WrapgRPCPlugin>"
    IMPORT_DIRS ${proto_import}
    PROTOC_OUT_DIR "${proto_out_server}"
)

target_include_directories(tst_grpc_client_end2end PRIVATE
    "${proto_out_include}"
)
