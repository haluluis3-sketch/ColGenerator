cmake_minimum_required(VERSION 3.22.1)
project(colgenerator_native_engine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(COLGEN_BUILD_TESTS "Build native C++ unit tests" OFF)

add_library(colgen_contracts INTERFACE)
target_include_directories(colgen_contracts INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(colgen_contracts INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(colgen_contracts INTERFACE /W4 /permissive-)
else()
    target_compile_options(colgen_contracts INTERFACE -Wall -Wextra -Wpedantic -fvisibility=hidden)
endif()

add_library(colgen_geom STATIC src/geom/geometry_reconstruction.cpp src/geom/geometry_lifecycle.cpp)
target_link_libraries(colgen_geom PUBLIC colgen_contracts)

add_library(colgen_col STATIC src/serialize/col_codec.cpp)
target_link_libraries(colgen_col PUBLIC colgen_contracts)

# Safe RenderWare chunk traversal is isolated from format-specific geometry decoding.
add_library(colgen_dff STATIC src/dff/dff_chunk_parser.cpp src/dff/dff_document_model.cpp src/dff/dff_geometry_intake.cpp)
target_link_libraries(colgen_dff PUBLIC colgen_contracts colgen_geom)

add_library(colgen_spatial STATIC src/spatial/structural_analysis.cpp)
target_link_libraries(colgen_spatial PUBLIC colgen_contracts colgen_col)

add_library(colgen_basic_col STATIC src/col_geom/basic_collision_generator.cpp)
target_link_libraries(colgen_basic_col PUBLIC colgen_contracts colgen_col colgen_spatial)

add_library(colgen_dff_pipeline STATIC src/dff/dff_collision_pipeline.cpp)
target_link_libraries(colgen_dff_pipeline PUBLIC colgen_contracts colgen_dff colgen_geom colgen_basic_col)

set(COLGEN_JNI_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../native-bridge/src/main/cpp/colgen_jni.cpp")
if(ANDROID AND EXISTS "${COLGEN_JNI_SRC}")
    add_library(colgen_jni SHARED "${COLGEN_JNI_SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/../native-bridge/src/main/cpp/dff_pipeline_jni.cpp")
    target_link_libraries(colgen_jni PRIVATE colgen_contracts colgen_geom colgen_col colgen_dff colgen_spatial colgen_basic_col colgen_dff_pipeline log)
endif()

if(COLGEN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
