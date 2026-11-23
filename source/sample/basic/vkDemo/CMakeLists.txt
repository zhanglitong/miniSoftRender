set(TARGET_NAME vkDemo)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp) 

# 2. 自动建立目录树
# ${CMAKE_CURRENT_SOURCE_DIR} 是物理路径的根，生成的 IDE 结构将与之对齐
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})


message(STATUS "Using module to find Vulkan")

find_package(Vulkan REQUIRED)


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
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_XCB_KHR")
    ENDIF()
ENDIF()

# shader 编译已移至公共 CompileShaders 目标（source/CMakeLists.txt），
# 本文件仅保留 shader/pipeline 源文件列出便于 IDE 浏览

set(SHADER_SRC_DIR      ${CMAKE_SOURCE_DIR}/bin/data/shader/source)

set(PIPELINE_DIR        ${CMAKE_SOURCE_DIR}/bin/data/pipeline)

file(GLOB_RECURSE SHADER_SOURCES 
    "${SHADER_SRC_DIR}/*.vert" 
    "${SHADER_SRC_DIR}/*.frag" 
    "${SHADER_SRC_DIR}/*.comp" 
    "${SHADER_SRC_DIR}/*.geom" 
    "${SHADER_SRC_DIR}/*.tesc" 
    "${SHADER_SRC_DIR}/*.tese" 
    "${SHADER_SRC_DIR}/*.mesh" 
    "${SHADER_SRC_DIR}/*.task" 
    "${SHADER_SRC_DIR}/*.rgen" 
    "${SHADER_SRC_DIR}/*.rchit" 
    "${SHADER_SRC_DIR}/*.rmiss" 
    "${SHADER_SRC_DIR}/*.rcall" 
    "${SHADER_SRC_DIR}/*.rahit" 
    "${SHADER_SRC_DIR}/*.rint" 
    "${SHADER_SRC_DIR}/*.glsl"
)

file(GLOB_RECURSE PIPELINE_LIST
    "${PIPELINE_DIR}/*.xml" 
)

source_group(TREE "${SHADER_SRC_DIR}" PREFIX "shader"   FILES ${SHADER_SOURCES})

source_group(TREE "${PIPELINE_DIR}"   PREFIX "pipeline" FILES ${PIPELINE_LIST})


message(STATUS "Shader sources: ${SHADER_SOURCES}")

add_executable(${TARGET_NAME}
        ${HEADER_FILES}
        ${SOURCE_FILES}
        ${SHADER_SOURCES}
        ${PIPELINE_LIST}
)

target_include_directories(${TARGET_NAME} PUBLIC ${CMAKE_SOURCE_DIR}/../../../inc)

target_link_libraries(${TARGET_NAME} PUBLIC Vulkan::Headers)
target_link_libraries(${TARGET_NAME} PRIVATE core)
target_link_libraries(${TARGET_NAME} PRIVATE rs.vulkan)
target_link_libraries(${TARGET_NAME} PRIVATE rs.webgpu)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PUBLIC -D_LINUX_ -D_UNUSE_SIMD)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()



target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "sample/basic/window")

