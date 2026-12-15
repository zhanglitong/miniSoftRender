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

add_executable(${TARGET_NAME}
        ${HEADER_FILES}
        ${SOURCE_FILES}
        # FEDXTCompressor 符号未从 core 导出,这里直接编进基准程序
        ../../../core/image/FEDXTCompressor.cpp
        ${OPENS3TC_SOURCES}
)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PUBLIC -D_PR_LINUX_ -DWIZ_UNUSE_SIMD)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

# 与 core 一致:FEDXTCompressor 的 SSE2 路径在 32 位 x86 需要显式 -msse2
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i.86|AMD64|amd64|x86_64)$")
    target_compile_options(${TARGET_NAME} PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-msse2>)
endif()

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")

target_link_libraries(${TARGET_NAME} core)
