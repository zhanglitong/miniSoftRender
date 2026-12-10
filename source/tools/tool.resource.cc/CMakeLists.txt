cmake_minimum_required(VERSION 3.15)

set(TARGET_NAME tool.resource.cc)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp) 

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

add_executable(${TARGET_NAME}
	${HEADER_FILES}
	${SOURCE_FILES}
)

# 复用引擎的编码转换实现,保证工具与运行时的编码行为一致
target_sources(${TARGET_NAME} PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../core/FEEncoding.cpp
)
target_include_directories(${TARGET_NAME} PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../inc
)

# macOS 的 iconv 由 libiconv 提供(由 FEEncoding 的 ANSI/UTF-8 转换使用)
if (APPLE)
	find_package(Iconv)
	if (Iconv_FOUND)
		target_link_libraries(${TARGET_NAME} PRIVATE Iconv::Iconv)
	endif()
endif()

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

target_include_directories(${TARGET_NAME} PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
)
target_include_directories(${TARGET_NAME} PRIVATE 
    ${FLEX_INCLUDE_DIRS}
)

# 工具独立编译 FEEncoding 源码,不链接引擎库(避免与 core 的构建期调用形成循环依赖)
# 这里把 FE_API 重定义为空,避免 exe 内的 dllexport/dllimport 语义
target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS -DFE_API=)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "tools")

# -------------------------------------------------------------------------
# 静态链接 C/C++ 运行时，生成不依赖运行时 DLL 的独立可执行文件
#   MSVC  : /MT (Release) /MTd (Debug)  →  静态 CRT，不依赖 vcruntime/msvcp/ucrt DLL
#   GCC   : -static 静态链接所有库（含 libstdc++/libgcc/libwinpthread 等）
# -------------------------------------------------------------------------
if(MSVC)
    # 将默认的动态 CRT (/MD /MDd) 替换为静态 CRT (/MT /MTd)
    foreach(_cfg "" "_DEBUG" "_RELEASE" "_MINSIZEREL" "_RELWITHDEBINFO")
        string(REPLACE "/MD" "/MT" CMAKE_CXX_FLAGS${_cfg} "${CMAKE_CXX_FLAGS${_cfg}}")
        string(REPLACE "/MD" "/MT" CMAKE_C_FLAGS${_cfg}   "${CMAKE_C_FLAGS${_cfg}}")
    endforeach()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_link_options(${TARGET_NAME} PRIVATE
        -static
        -static-libgcc
        -static-libstdc++
    )
endif()

# -------------------------------------------------------------------------
# 自动化测试:验证 .fers / .cpp 生成产物与错误返回码
#   运行: ctest -C Debug -R tool.resource.cc --output-on-failure
# -------------------------------------------------------------------------
add_test(NAME tool.resource.cc.test
         COMMAND ${CMAKE_COMMAND}
                 -DTOOL=$<TARGET_FILE:${TARGET_NAME}>
                 -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                 -DOUT=${CMAKE_CURRENT_BINARY_DIR}/test_out
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_tests.cmake
)
set_tests_properties(tool.resource.cc.test PROPERTIES LABELS "tool.resource.cc")