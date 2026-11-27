cmake_minimum_required(VERSION 3.12)

project(NfsV41)

find_package(OpenSSL REQUIRED)

add_subdirectory(xdr)
add_subdirectory(vn)
add_subdirectory(srv)
