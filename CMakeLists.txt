cmake_minimum_required(VERSION 3.10)
project(AscendQtVdecSample LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- Qt ----
find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets OpenGL)

# Enable automatic MOC, UIC, and RCC
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# ---- Ascend / CANN ----
set(CMAKE_CXX_FLAGS_RELEASE "-fPIC -O2 -Wall")

set(INC_PATH $ENV{DDK_PATH})
if (NOT DEFINED ENV{DDK_PATH})
    set(INC_PATH "/usr/local/Ascend")
    message(STATUS "set default INC_PATH: ${INC_PATH}")
else ()
    message(STATUS "env INC_PATH: ${INC_PATH}")
endif()

set(LIB_PATH $ENV{NPU_HOST_LIB})
# Dynamic libraries in the stub directory can only be used for compilation
if (NOT DEFINED ENV{NPU_HOST_LIB})
    set(LIB_PATH "/usr/local/Ascend/runtime/lib64/stub/")
    message(STATUS "set default LIB_PATH: ${LIB_PATH}")
else ()
    message(STATUS "env LIB_PATH: ${LIB_PATH}")
endif()

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/AscendVdec
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Widget
    ${INC_PATH}/runtime/include/acl/
    ${INC_PATH}/runtime/include/acl/dvpp
)

link_directories(
    ${LIB_PATH}
)

# ---- 分层编译 ----

# 1. AscendVdec 核心 (纯 C++)
add_library(AscendVdecCore STATIC
    src/AscendVdec/VdecCore.cpp
)
target_include_directories(AscendVdecCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/AscendVdec
)
target_link_libraries(AscendVdecCore
    libacl_dvpp_mpi.so
    libascendcl.so
    pthread
    stdc++
)

# 2. Widget 模块
add_library(Widget STATIC
    src/Widget/YuvGLWidget.cpp
)
target_include_directories(Widget PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Widget
)
target_link_libraries(Widget
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::OpenGL
)

# 3. Qt 适配层
add_library(VdecDecoder STATIC
    src/VdecDecoder.cpp
)
target_include_directories(VdecDecoder PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(VdecDecoder
    AscendVdecCore
    Qt5::Core
)

# 4. 主程序
add_executable(${PROJECT_NAME}
    src/main.cpp
)
target_link_libraries(${PROJECT_NAME}
    VdecDecoder
    Widget
    Qt5::Widgets
)

# 运行时库搜索路径（可视情况调整）
set_target_properties(${PROJECT_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    INSTALL_RPATH "${ASCEND_ROOT}/acllib/lib64"
)