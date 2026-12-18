cmake_minimum_required(VERSION 3.15)

set(TARGET_NAME FEPKUNPack)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

# 授权校验:本工具以 /MT 独立运行库构建,不能链接默认 /MD 的 licensecc/license.client,
# 因此把同一份源码直接编进本目标
get_property(LCC_SOURCES GLOBAL PROPERTY LCC_SOURCES)

add_executable(${TARGET_NAME}
	${HEADER_FILES}
	${SOURCE_FILES}
	# 复用引擎的 fepk 读写与索引实现,避免工具内维护重复代码
	${CMAKE_CURRENT_SOURCE_DIR}/../../core/fileFormat/db/fepk/FETilePackage.cpp
	# 复用引擎的编码转换
	${CMAKE_CURRENT_SOURCE_DIR}/../../core/FEEncoding.cpp
	# 授权校验:服务端会话 + 本地 licensecc 校验 + WinHTTP 下载
	${CMAKE_CURRENT_SOURCE_DIR}/../license.client/license_client.cpp
	${LCC_SOURCES}
)

# 三方源码不在本仓库代码规范内,关闭其告警
if(MSVC AND LCC_SOURCES)
	set_source_files_properties(${LCC_SOURCES}
		PROPERTIES COMPILE_OPTIONS "/w")
endif()

target_include_directories(${TARGET_NAME} PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../inc
	${CMAKE_CURRENT_SOURCE_DIR}/../license.client
	${CMAKE_CURRENT_SOURCE_DIR}/../../external/licensecc/include
	${CMAKE_CURRENT_SOURCE_DIR}/../../external/licensecc/projects/miniSoftRender/include/licensecc/miniSoftRender
)

target_compile_definitions(${TARGET_NAME} PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS FE_EXPORTS)

if(WIN32)
	# licensecc:bcrypt/crypt32/ws2_32/iphlpapi;license.client:WinHTTP/Shell
	target_link_libraries(${TARGET_NAME} PRIVATE
		bcrypt crypt32 ws2_32 iphlpapi advapi32 winhttp shell32)
endif()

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
