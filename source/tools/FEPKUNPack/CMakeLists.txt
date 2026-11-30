cmake_minimum_required(VERSION 3.15)

set(TARGET_NAME FEPKUNPack)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

add_executable(${TARGET_NAME}
	${HEADER_FILES}
	${SOURCE_FILES}
	# 复用引擎的 fepk 读写与索引实现,避免工具内维护重复代码
	${CMAKE_CURRENT_SOURCE_DIR}/../../core/fileFormat/FETilePackage.cpp
)

target_include_directories(${TARGET_NAME} PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../inc
)

target_compile_definitions(${TARGET_NAME} PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS FE_EXPORTS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "tools")

# -------------------------------------------------------------------------
# 静态链接 C/C++ 运行时，生成不依赖运行时 DLL 的独立可执行文件
#   MSVC  : /MT (Release) /MTd (Debug)
#   GCC   : -static 静态链接所有库
# -------------------------------------------------------------------------
if(MSVC)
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
