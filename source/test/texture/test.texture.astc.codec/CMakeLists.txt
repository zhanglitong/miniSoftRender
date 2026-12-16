set(TARGET_NAME test.texture.astc.codec)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

# 被测模块:三个 ASTC 编解码实现直接编进测试程序(它们不导出 DLL 符号,
# 自身也不包含任何第三方头文件、不依赖 libktx);
# libktx 只在测试里作为编解码结果的比对基准(astcenc 解码 / 编码)
set(ASTC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image")

# SSE2 内核在主 TU 内,AVX2 内核各自是独立 TU(需单独开启 AVX2,运行期探测后才进入)
set(ASTC_AVX2_SRCS
        ${ASTC_ROOT}/FEAstc4x4AVX2.cpp
        ${ASTC_ROOT}/FEAstc6x6AVX2.cpp
        ${ASTC_ROOT}/FEAstc8x8AVX2.cpp
)

add_executable(${TARGET_NAME}
        ${HEADER_FILES}
        ${SOURCE_FILES}
        ${ASTC_ROOT}/FEAstc4x4.cpp
        ${ASTC_ROOT}/FEAstc6x6.cpp
        ${ASTC_ROOT}/FEAstc8x8.cpp
        ${ASTC_AVX2_SRCS}
)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i.86|AMD64|amd64|x86_64)$")
    target_compile_options(${TARGET_NAME} PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-msse2>)
    if(MSVC)
        set_source_files_properties(${ASTC_AVX2_SRCS} PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(${ASTC_AVX2_SRCS} PROPERTIES COMPILE_OPTIONS "-mavx2")
    endif()
endif()

target_link_libraries(${TARGET_NAME} ktx)

target_include_directories(${TARGET_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../inc)

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")
