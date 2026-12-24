set(TARGET_NAME rs.vulkan)

file(GLOB HEADER_FILES *.h *.hpp)
file(GLOB SOURCE_FILES *.c *.cc *.cpp)
file(GLOB SPIRV_SOURCE_FILES ${CMAKE_CURRENT_SOURCE_DIR}/../../inc/graphic/spirv-reflect/*.c *.cc *.cpp)

source_group("inc" FILES ${HEADER_FILES})
source_group("src" FILES ${SOURCE_FILES})
source_group("src/spirv-reflect" FILES ${SPIRV_SOURCE_FILES})

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../external)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../external/glm)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../external/webgpu/include)

# wgpu_native.lib 仅存在于 Windows 预编译包；Linux/WSL2 走纯 Vulkan 后端
if(WIN32)
    set(WGPU_NATIVE_LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../external/webgpu/lib/x64)
    find_library(
        WGPU_LIBRARY NAMES wgpu_native.lib
        HINTS ${WGPU_NATIVE_LIB_DIR}
        REQUIRED
    )
    message(STATUS ${WGPU_LIBRARY})
endif()

message(STATUS "Using module to find Vulkan")

find_package(Vulkan REQUIRED COMPONENTS shaderc_combined)

IF (NOT Vulkan_FOUND)
	message(FATAL_ERROR "Could not find Vulkan library!")
ELSE()
	message(STATUS ${Vulkan_LIBRARY})
ENDIF()

IF (Vulkan_FOUND)
	IF(WIN32)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_WIN32_KHR")
	ELSEIF(APPLE)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_MACOS_MVK")
	ELSEIF(ANDROID)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_ANDROID_KHR")
	ELSEIF(UNIX)
		# WSL2 默认无 X11/Wayland 显示服务，默认使用 headless surface；
		# 需要 XCB 窗口集成时传 -DFE_VULKAN_PLATFORM=XCB 并安装 libxcb1-dev
		string(TOUPPER "${FE_VULKAN_PLATFORM}" _FE_WSI)
		if(_FE_WSI STREQUAL "XCB")
			find_package(PkgConfig REQUIRED)
			pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_XCB_KHR")
			set(_FE_WSI_LIBS PkgConfig::XCB)
		else()
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_HEADLESS_EXT")
		endif()
	ENDIF()
ENDIF()

add_library(${TARGET_NAME} STATIC
			${HEADER_FILES}
			${SOURCE_FILES}
			${SPIRV_SOURCE_FILES}
)
target_include_directories(${TARGET_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../inc)

target_link_libraries(${TARGET_NAME} PRIVATE Vulkan::Headers)
target_link_libraries(${TARGET_NAME} PRIVATE Vulkan::Vulkan)
if(_FE_WSI_LIBS)
    target_link_libraries(${TARGET_NAME} PRIVATE ${_FE_WSI_LIBS})
endif()

if(WIN32)
    target_link_libraries(${TARGET_NAME} PRIVATE ${WGPU_LIBRARY})
endif()

target_link_libraries(${TARGET_NAME} PRIVATE Vulkan::shaderc_combined)

target_link_libraries(${TARGET_NAME} PRIVATE core)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PUBLIC -D_LINUX_ -D_UNUSE_SIMD)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "renderSystem")

set(INPUT_FILE		${CMAKE_CURRENT_SOURCE_DIR}/../../inc/graphic/FEShaderDefine.h)
set(OUTPUT_FILE		${CMAKE_SOURCE_DIR}/bin/data/shader/source/common/FEShaderDefine.h)

add_custom_target(CopyResources ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/bin/data/shader/source/common
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${INPUT_FILE} ${OUTPUT_FILE}
    DEPENDS ${INPUT_FILE}
    COMMENT "Copying ${INPUT_FILE} to ${OUTPUT_FILE} if changed"
)

add_dependencies(${TARGET_NAME} CopyResources)
