set(TARGET_NAME test.texture.dxt.encode)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

# FEBc1~FEBc5 的五套实现与各自调度器均为 core 内部符号(不导出 DLL),
# 这里把被测源文件直接编进测试程序
set(ENCODER_ROOT  "${CMAKE_CURRENT_SOURCE_DIR}/../../../core/image")
set(BC_AVX2_SRCS
        ${ENCODER_ROOT}/FEBc1AVX2.cpp
        ${ENCODER_ROOT}/FEBc2AVX2.cpp
        ${ENCODER_ROOT}/FEBc3AVX2.cpp
        ${ENCODER_ROOT}/FEBc4AVX2.cpp
        ${ENCODER_ROOT}/FEBc5AVX2.cpp)

add_executable(${TARGET_NAME}
        ${HEADER_FILES}
        ${SOURCE_FILES}
        ${ENCODER_ROOT}/FEBc1.cpp
        ${ENCODER_ROOT}/FEBc2.cpp
        ${ENCODER_ROOT}/FEBc3.cpp
        ${ENCODER_ROOT}/FEBc4.cpp
        ${ENCODER_ROOT}/FEBc5.cpp
        ${BC_AVX2_SRCS}
)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

# 与 core 一致:SSE2 在 32 位 x86 需要显式 -msse2;AVX2 只作用于五个 AVX2 源文件
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i.86|AMD64|amd64|x86_64)$")
    target_compile_options(${TARGET_NAME} PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-msse2>)
    if(MSVC)
        set_source_files_properties(${BC_AVX2_SRCS} PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(${BC_AVX2_SRCS} PROPERTIES COMPILE_OPTIONS "-mavx2")
    endif()
endif()

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")

# 只依赖引擎的公共头(FEFormat/FEDefine),不链接 core、不链接 ktx:
# 该目标能编译并运行,即证明 DXT 编码路径不依赖 libktx(也不依赖 stb_dxt,
# stb_dxt 仅在本测试中作为独立参考实现用于逐字节比对)
target_include_directories(${TARGET_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../inc)
