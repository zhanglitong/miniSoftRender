set(TARGET_NAME test.texture.blockcodec.bench)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

# openS3TC 为可选对比实现:源文件存在时才编入(缺失不影响基准构建)
set(OPENS3TC_SOURCES)
foreach(S3TC_NAME openS3TC_DXT1 openS3TC_DXT3 openS3TC_DXT5)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/${S3TC_NAME}.cpp")
        list(APPEND OPENS3TC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/${S3TC_NAME}.cpp")
    endif()
endforeach()

# FEBc1~FEBc5 的 AVX2 实现各自独立编译单元,必须与标量单元一起编入(符号未导出)
set(BC_AVX2_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/FEBc1AVX2.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/FEBc2AVX2.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/FEBc3AVX2.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/FEBc4AVX2.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image/FEBc5AVX2.cpp)

add_executable(${TARGET_NAME}
        ${HEADER_FILES}
        ${SOURCE_FILES}
        # FEBc1~FEBc5 的符号未从 core 导出,这里直接编进基准程序
        ../../../core/image/FEBc1.cpp
        ../../../core/image/FEBc2.cpp
        ../../../core/image/FEBc3.cpp
        ../../../core/image/FEBc4.cpp
        ../../../core/image/FEBc5.cpp
        ${BC_AVX2_SRCS}
        ${OPENS3TC_SOURCES}
)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PUBLIC -D_PR_LINUX_ -DWIZ_UNUSE_SIMD)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

# 与 core 一致:SSE2 在 32 位 x86 需要显式 -msse2
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i.86|AMD64|amd64|x86_64)$")
    target_compile_options(${TARGET_NAME} PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-msse2>)
    # AVX2 只作用于 AVX2 实现文件,其余源文件保持基础指令集
    if(MSVC)
        set_source_files_properties(${BC_AVX2_SRCS} PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(${BC_AVX2_SRCS} PROPERTIES COMPILE_OPTIONS "-mavx2")
    endif()
endif()

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")

# 基准只用到头文件形式的格式/编解码实现(如上注释,FEBc1~FEBc5 的符号未从 core 导出),
# 因此不链接 core,避免无关的引擎重建拖慢纯 CPU 基准的构建
target_include_directories(${TARGET_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../inc
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../external)
