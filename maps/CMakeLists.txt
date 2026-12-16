cmake_minimum_required(VERSION 3.12)

set(CMAKE_BUILD_TYPE "Debug")

project(WebLogin)

find_package(OpenSSL REQUIRED)
find_library(fdb_c
  NAMES fdb_c
  PATHS /usr/local/lib
  NO_DEFAULT_PATH
)

################################
# define contents of libweblogin
################################
add_library(weblogin STATIC)
target_sources(weblogin
  PRIVATE
    weblogin.cc

  PUBLIC
    FILE_SET webloginHeaders
    TYPE HEADERS
    BASE_DIRS
      .
    FILES
      weblogin.h
)
target_link_libraries(OpenSSL::SSL)

################################
# Define weblogintest
################################
add_executable(weblogintest)
target_sources(weblogintest
  PRIVATE
    weblogintest.cc
)
target_link_libraries(weblogintest
  PRIVATE
    weblogin
    OpenSSL::SSL
)

################################
# Define test_fdb
################################
add_executable(test_fdb)
target_sources(test_fdb
  PRIVATE
    test_fdb.cc
)
target_link_libraries(test_fdb
    fdb_c
)
