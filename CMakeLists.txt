cmake_minimum_required(VERSION 3.20)
project(free3d CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenCASCADE REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(CURL REQUIRED)

# libdxfrw（第三方 DXF 读写库，源码集成）
set(LIBDXFRW_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libdxfrw)
include(${LIBDXFRW_DIR}/libdxfrw_sources.cmake)
add_library(dxfrw STATIC ${LIBDXFRW_SOURCES})
target_include_directories(dxfrw PUBLIC
  ${LIBDXFRW_DIR}/src
  ${LIBDXFRW_DIR}/src/intern
)
target_compile_features(dxfrw PUBLIC cxx_std_17)

add_executable(free3d
  src/main.cpp
  src/params.h
  src/params.cpp
  src/dxf_out.cpp
  src/dxf_out.h
  src/dxf_in.cpp
  src/dxf_in.h
  src/step_out.cpp
  src/step_out.h
  src/vision.cpp
  src/vision.h
)

target_include_directories(free3d PRIVATE src)

target_link_libraries(free3d
  TKernel
  TKMath
  TKG2d
  TKG3d
  TKGeomBase
  TKBRep
  TKTopAlgo
  TKPrim
  TKBool
  TKBO
  TKFillet
  TKOffset
  TKDESTEP
  TKXSBase
  nlohmann_json::nlohmann_json
  CURL::libcurl
  dxfrw
)
