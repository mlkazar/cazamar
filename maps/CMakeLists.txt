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
# define contents of libmapdb
################################
add_library(mapdb STATIC)
target_sources(mapdb
  PRIVATE
    mapdb.cc

  PUBLIC
    FILE_SET mapdbHeaders
    TYPE HEADERS
    BASE_DIRS
      .
    FILES
      mapdb.h
)
target_link_libraries(mapdb
    fdb_c
)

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
    mapdb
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

################################
# Define test_mapdb
################################
add_executable(test_mapdb)
target_sources(test_mapdb
  PRIVATE
    test_mapdb.cc
)
target_link_libraries(test_mapdb
    mapdb
)

################################
# Define srv
################################
add_executable(srv)
target_sources(srv
  PRIVATE
    srv.cc
)
target_link_libraries(srv
    mapdb
    OpenSSL::SSL
)
