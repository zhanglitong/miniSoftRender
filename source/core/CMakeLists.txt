set(TARGET_NAME core)

file(GLOB_RECURSE HEADER_FILES CONFIGURE_DEPENDS *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES CONFIGURE_DEPENDS *.c *.cc *.cpp)
list(FILTER SOURCE_FILES EXCLUDE REGEX "\\.fers\\.cpp$")


if(WIN32)
    set(PRRS_COMPILE      ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/tool.resource.cc.exe)
else()
    set(PRRS_COMPILE      ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/tool.resource.cc)
endif()
if(WIN32)
    set(PRRS_DATA_ROOT        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/../data)
    set(PRRS_BIN_ROOT         ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/../data)
else()
    # Linux 产物输出到 bin/<Platform><Config><Arch>，引擎资源仍统一存放于源码树 bin/data
    set(PRRS_DATA_ROOT        ${CMAKE_SOURCE_DIR}/bin/data)
    set(PRRS_BIN_ROOT         ${CMAKE_SOURCE_DIR}/bin/data)
endif()

# 获取引擎的数据目录，编译器使用它来计算相对目录
get_filename_component(ABS_PATH			${PRRS_DATA_ROOT}	ABSOLUTE)
get_filename_component(ABS_BIN_PATH		${PRRS_BIN_ROOT}	ABSOLUTE)

# 收集用户自定义的fers文件
file(GLOB_RECURSE fers_files "*.fers")
  
set(DIR_LIST "pipeline" "shader" "fonts")

foreach(cDir ${DIR_LIST})
    set(FERS_INPUT   ${ABS_PATH}/${cDir})
    set(FERS_OUTPUT  ${CMAKE_CURRENT_LIST_DIR}/${cDir}.fers)

    file(GLOB_RECURSE FERS_DIR_DEPS "${FERS_INPUT}/*")

    add_custom_command(
            PRE_BUILD
            WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
            OUTPUT  ${FERS_OUTPUT}
            COMMAND ${PRRS_COMPILE} -w ${ABS_BIN_PATH} -m dir -i ${FERS_INPUT} -f ${FERS_OUTPUT}
            DEPENDS ${FERS_DIR_DEPS}

            COMMENT "compile sub dir to .fers ->${FERS_INPUT}/${cDir}"
        )
        list(APPEND PRRS_OUTPUTS ${FERS_OUTPUT})
endforeach()

# ===== 内置资源源文件:仅列出便于 IDE 浏览 =====
# 实际打包由上面的 .fers 规则完成,这里把参与打包的源文件挂到 core 目标上,
# 按 DIR_LIST 分目录建立 source_group;过滤掉构建产物(.spv/.bak 等)
set(FERS_SRC_PATTERNS
    *.xml *.txt *.h
    *.vert *.frag *.comp *.geom *.tesc *.tese *.mesh *.task
    *.rgen *.rchit *.rmiss *.rcall *.rahit *.rint
    *.glsl *.wgls
    *.ttf *.ttc *.otf
)
set(FERS_SRC_FILES)
foreach(cDir ${DIR_LIST})
    set(cDIR_SRC_FILES)
    foreach(cPattern ${FERS_SRC_PATTERNS})
        file(GLOB_RECURSE cMATCH "${ABS_PATH}/${cDir}/${cPattern}")
        list(APPEND cDIR_SRC_FILES ${cMATCH})
    endforeach()
    if(cDIR_SRC_FILES)
        source_group(TREE "${ABS_PATH}/${cDir}" PREFIX "data/${cDir}" FILES ${cDIR_SRC_FILES})
        list(APPEND FERS_SRC_FILES ${cDIR_SRC_FILES})
    endif()
endforeach()



foreach(userFERS ${fers_files})
    list(APPEND PRRS_OUTPUTS ${userFERS})
endforeach()
list(REMOVE_DUPLICATES PRRS_OUTPUTS)


foreach(prrs_file ${PRRS_OUTPUTS})
    get_filename_component(fers_name ${prrs_file} NAME_WE)

    set(FERS_INPUT   ${prrs_file})
    set(FERS_OUTPUT  ${prrs_file}.cpp)

    # 构建规则（适用所有生成器）
    add_custom_command(
        WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
        OUTPUT  ${FERS_OUTPUT}
        COMMAND ${PRRS_COMPILE} -w ${ABS_PATH} -m fers -i ${FERS_INPUT} -o ${FERS_OUTPUT}
        DEPENDS ${FERS_INPUT}
        COMMENT "compile resource file ${FERS_INPUT}"
    )
    list(APPEND FERS_CPPS ${FERS_OUTPUT})

    # VS 单文件右键编译：设置 CustomBuild 属性，右键 → Compile 即可单独编译此文件
    set_source_files_properties(${prrs_file} PROPERTIES
        VS_TOOL_OVERRIDE "CustomBuild"
        VS_SETTINGS "Command=${PRRS_COMPILE} -w \"${ABS_PATH}\" -m fers -i \"${FERS_INPUT}\" -o \"${FERS_OUTPUT}\";Outputs=${FERS_OUTPUT};AdditionalDependencies=${FERS_INPUT};Message=Compiling ${fers_name}.fers"
    )
endforeach()


file(GLOB_RECURSE INC_FILES "../inc/*.h"  "../inc/*.hpp")

# 2. 自动建立目录树
# ${CMAKE_CURRENT_SOURCE_DIR} 是物理路径的根，生成的 IDE 结构将与之对齐
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

get_filename_component(INC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../inc" ABSOLUTE)
source_group(TREE "${INC_ROOT}" PREFIX "inc" FILES ${INC_FILES})


source_group(fers       FILES ${PRRS_OUTPUTS})
source_group(fers_cxx   FILES ${FERS_CPPS})


# ===== FreeType:源码内置(仅用于 SDF 字体烘焙) =====
# 禁用全部外部依赖(zlib/png/bzip2/harfbuzz/brotli),构建自包含的静态库。
# 变量在子目录中可见,option() 见其已定义即不再覆盖。
set(FT_DISABLE_ZLIB      TRUE)
set(FT_DISABLE_BZIP2     TRUE)
set(FT_DISABLE_PNG       TRUE)
set(FT_DISABLE_HARFBUZZ  TRUE)
set(FT_DISABLE_BROTLI    TRUE)
set(SKIP_INSTALL_ALL     TRUE)
set(_FE_SAVED_CMAKE_FOLDER "${CMAKE_FOLDER}")
set(CMAKE_FOLDER "3rdparty/freetype")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../external/freetype"
                 "${CMAKE_BINARY_DIR}/freetype")
set(CMAKE_FOLDER "${_FE_SAVED_CMAKE_FOLDER}")
unset(_FE_SAVED_CMAKE_FOLDER)

# ===== libktx:源码内置(KTX/KTX2 纹理加载,KTX-Software v4.0,本地源码同步)=====
# 静态库直接编入 core;关闭工具/测试/文档/JNI/Python/JS 等附属目标,
# 只保留读写核心(含 BasisU/ETC1S/UASTC transcode 到 RGBA32 的能力)
set(KTX_FEATURE_TESTS OFF  CACHE BOOL "" FORCE)
set(KTX_FEATURE_TOOLS OFF  CACHE BOOL "" FORCE)
set(KTX_FEATURE_DOC   OFF  CACHE BOOL "" FORCE)
set(KTX_FEATURE_JNI   OFF  CACHE BOOL "" FORCE)
set(KTX_FEATURE_PY    OFF  CACHE BOOL "" FORCE)
set(KTX_FEATURE_JS    OFF  CACHE BOOL "" FORCE)
set(KTX_WERROR        OFF  CACHE BOOL "" FORCE)
# 只用完整版 ktx;关闭只读版 ktx_read(与 ktx 重复的第二个静态库,引擎不使用)
set(LIBKTX_VERSION_READ_ONLY OFF CACHE BOOL "" FORCE)
# ktx 主库及内部依赖目标(basisu encoder/obj_basisu_cbind/dfdutils/dfd2vk_inl/
# vk2dfd_inl/astcenc-*/objUtil/ktx_version)统一归入解决方案文件夹
# 3rdparty/ktx,避免 IDE 工程树被第三方目标刷屏
set(_FE_SAVED_CMAKE_FOLDER "${CMAKE_FOLDER}")
set(CMAKE_FOLDER "3rdparty/ktx")
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../external/ktx"
                 "${CMAKE_BINARY_DIR}/ktx")
set(CMAKE_FOLDER "${_FE_SAVED_CMAKE_FOLDER}")
unset(_FE_SAVED_CMAKE_FOLDER)

# ===== Lua 5.4.7:源码内置(嵌入脚本,最小拷贝,排除 lua/luac 独立 CLI)=====
set(_FE_SAVED_CMAKE_FOLDER "${CMAKE_FOLDER}")
set(CMAKE_FOLDER "3rdparty/lua")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../external/lua"
                 "${CMAKE_BINARY_DIR}/lua")
set(CMAKE_FOLDER "${_FE_SAVED_CMAKE_FOLDER}")
unset(_FE_SAVED_CMAKE_FOLDER)

# ===== QuickJS-NG:源码内置(嵌入脚本,最小拷贝,排除 qjs/qjsc 独立 CLI 与 libc)=====
set(_FE_SAVED_CMAKE_FOLDER "${CMAKE_FOLDER}")
set(CMAKE_FOLDER "3rdparty/quickjs")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../external/quickjs"
                 "${CMAKE_BINARY_DIR}/quickjs")
set(CMAKE_FOLDER "${_FE_SAVED_CMAKE_FOLDER}")
unset(_FE_SAVED_CMAKE_FOLDER)

# ===== cpp-httplib 0.62.0:源码内置(header-only,单编译单元,自包含无外部依赖)=====
set(_FE_SAVED_CMAKE_FOLDER "${CMAKE_FOLDER}")
set(CMAKE_FOLDER "3rdparty/httplib")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../external/httplib"
                 "${CMAKE_BINARY_DIR}/httplib")
set(CMAKE_FOLDER "${_FE_SAVED_CMAKE_FOLDER}")
unset(_FE_SAVED_CMAKE_FOLDER)

add_library(${TARGET_NAME} SHARED
            ${HEADER_FILES}
		    ${SOURCE_FILES}
            ${INC_FILES}
            ${PRRS_OUTPUTS}
            ${FERS_CPPS}
            ${FERS_SRC_FILES}
)
target_compile_definitions(${TARGET_NAME} PRIVATE FE_EXPORTS)
if(MSVC)
    set_target_properties(${TARGET_NAME} PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# FreeType 以源码形式链接进 core(PUBLIC include 目录提供 <ft2build.h>)
target_link_libraries(${TARGET_NAME} PRIVATE freetype)

# libktx 静态库编入 core(PUBLIC include 目录提供 <ktx.h>)
target_link_libraries(${TARGET_NAME} PRIVATE ktx)

# Lua 静态库编入 core(PUBLIC include 目录提供 <lua.hpp>)
target_link_libraries(${TARGET_NAME} PRIVATE lua)

# QuickJS-NG 静态库编入 core(PUBLIC include 目录提供 <quickjs.h>)
target_link_libraries(${TARGET_NAME} PRIVATE quickjs)

# cpp-httplib 静态库编入 core(PUBLIC include 目录提供 <httplib.h>)
target_link_libraries(${TARGET_NAME} PRIVATE httplib)

# ===== FEBoolean:manifold 布尔运算(源码移植,目录已并入 core,直接编入 core.dll)=====
# 该版本 manifold 不使用 TBB / std::execution,MANIFOLD_PAR=-1 走串行分支
target_compile_definitions(${TARGET_NAME} PRIVATE MANIFOLD_PAR=-1)
target_include_directories(${TARGET_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/boolean/include
    ${CMAKE_CURRENT_SOURCE_DIR}/boolean/src)

# 移植代码沿用上游风格:按文件单独关闭告警,并补 glm 扩展与平台宏
file(GLOB_RECURSE FEBOOLEAN_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/boolean/src/*.cpp)
set(FEBOOLEAN_SOURCES_DEFS
    GLM_ENABLE_EXPERIMENTAL
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    _USE_MATH_DEFINES)
if(MSVC)
    # /w 只能把告警级别降到 0,MSVC STL 头会用 _STL_WARNING_LEVEL 抬回 /W4,
    # 需再补 /wd4267 逐条穿透,避免 size_t->int 的 C4267 刷屏
    set_source_files_properties(${FEBOOLEAN_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/w;/wd4267"
        COMPILE_DEFINITIONS "${FEBOOLEAN_SOURCES_DEFS}")
else()
    set_source_files_properties(${FEBOOLEAN_SOURCES} PROPERTIES
        COMPILE_DEFINITIONS "${FEBOOLEAN_SOURCES_DEFS}")
endif()

# ===== SIMD 编译开关(GCC/Clang 必须显式声明目标特性;MSVC 由 /arch 或 x64 默认 SSE2 覆盖)=====
if(NOT MSVC)
    # ASTC 的 SSE 路径用到 _mm_min_epi16/_mm_extract_epi32 等 SSE4.1 指令;
    # AVX2 实现已并入基础文件,由源文件内的 pragma GCC target 局部开启,无需整文件 -mavx2
    set(CORE_SSE41_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/image/FEAstc4x4.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/image/FEAstc6x6.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/image/FEAstc8x8.cpp)
    set_source_files_properties(${CORE_SSE41_SOURCES} PROPERTIES COMPILE_OPTIONS "-msse4.1")
endif()


add_dependencies(${TARGET_NAME} tool.resource.cc)

target_include_directories(${TARGET_NAME} PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/../inc)


target_compile_options(${TARGET_NAME} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/bigobj>
    # -mbig-obj 仅适用于 PE/COFF 目标(MinGW)；Linux ELF 的 GAS 不识别该选项
    $<$<AND:$<CXX_COMPILER_ID:GNU>,$<PLATFORM_ID:Windows>>:-Wa,-mbig-obj>
)

# FEBc1~FEBc5 的 SSE2 路径:能力宏由编译器预定义决定(__SSE2__ / _M_X64),
# x86-64 默认已开启;32 位 x86 需要显式 -msse2,否则会静默回退标量实现。
# 非 x86 架构(ARM 等)不加该选项,自动走标量实现。
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i.86|AMD64|amd64|x86_64)$")
    target_compile_options(${TARGET_NAME} PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-msse2>)
endif()

# FEBc1~FEBc5 / FEAstc* 的 AVX2 实现已并入各自的基础源文件,由文件内的
# #pragma GCC target("avx2") 局部开启;整个 core 仍保持基础指令集,避免依赖 AVX2 CPU。
# 运行期由各模块的 xxxAvx2Supported() 探测后再进入,不支持时回退 SSE2/标量实现。

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
    # FEShaderHelper.cpp 使用 shaderc C++ API；libcore.so 需直接解析这些符号
    find_package(Vulkan REQUIRED COMPONENTS shaderc_combined)
    find_package(Threads REQUIRED)
    target_link_libraries(${TARGET_NAME} PRIVATE
        Vulkan::shaderc_combined Threads::Threads ${CMAKE_DL_LIBS})
endif()
target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

