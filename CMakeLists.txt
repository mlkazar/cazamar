cmake_minimum_required(VERSION 3.12)

set(CMAKE_BUILD_TYPE "Debug")

project(System)

find_package(OpenSSL REQUIRED)
find_package(CURL REQUIRED)

add_subdirectory(rpc)
add_subdirectory(voter)
add_subdirectory(fin)
add_subdirectory(mfand)
add_subdirectory(nfs-mlk)
add_subdirectory(radio)
add_subdirectory(vaccine)
