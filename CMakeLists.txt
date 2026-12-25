cmake_minimum_required (VERSION 3.12)

project ("miniSoftRender" LANGUAGES C CXX)

# 启用 ctest,供各工具/测试目标注册 add_test
enable_testing()

# ===== 平台开关：默认值保持 Windows 行为完全不变 =====
# Linux/WSL2 无 wgpu_native.lib 与 WinHTTP/WebView2，按平台自动裁剪
if(WIN32)
    set(_FE_DEFAULT_WEBGPU ON)
    set(_FE_DEFAULT_WIN_TOOLS ON)
else()
    set(_FE_DEFAULT_WEBGPU OFF)
    set(_FE_DEFAULT_WIN_TOOLS OFF)
endif()
option(FE_ENABLE_WEBGPU       "Build WebGPU backend (requires wgpu_native)" ${_FE_DEFAULT_WEBGPU})
option(FE_BUILD_WINDOWS_TOOLS "Build Windows-only license/WebView2 tools"   ${_FE_DEFAULT_WIN_TOOLS})
set(FE_VULKAN_PLATFORM "" CACHE STRING "Linux Vulkan WSI platform: HEADLESS (default) or XCB")

# /W4、/std:c++17 是 cl 专属选项,传给 GCC/Clang 会报 unknown option,
# 必须限定在 MSVC 分支;非 MSVC 的 C++ 标准由下面的 CMAKE_CXX_STANDARD 指定
if(MSVC)
    # /std:c++17 只适用于 C++,传给 C 源文件会与第三方库(如 ktx)的 /std:c11 冲突
    add_compile_options(/W4 $<$<COMPILE_LANGUAGE:CXX>:/std:c++17>)
    add_compile_options(/wd4201 /wd4996 /wd4244 /wd4505 /EHsc)
else()
    add_compile_options(-Wno-deprecated-declarations -Wno-conversion)
    # freetype/ktx/lua/quickjs 以静态库编入 libcore.so，必须统一启用 PIC，
    # 否则链接共享库时报 "relocation R_X86_64_32 can not be used when making a shared object"
    add_compile_options(-fPIC)
    # 单配置生成器(Ninja/Make)下显式保证调试符号，便于 WSL2 + GDB 源码级调试
    set(CMAKE_C_FLAGS_DEBUG   "${CMAKE_C_FLAGS_DEBUG} -g -O0")
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -g -O0")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO   "${CMAKE_C_FLAGS_RELWITHDEBINFO} -O2 -g")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO} -O2 -g")
endif()


# 如果支持，请为 MSVC 编译器启用热重载。
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

if (MSVC)
	add_compile_options("-utf-8")
   # target_compile_options(${TARGET} PRIVATE /W4)
elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # target_compile_options(${TARGET} PRIVATE -Wall -Wextra)  # 对应 /W4 的级别
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# release 也生成调试信息(PDB):崩溃/debugbreak 时可查堆栈;保留 /O2 优化
# 注意 core 等以 DLL 形式链接,SHARED 链接器也必须 /DEBUG,否则 dll 无 PDB
if(MSVC)
    # 显式固定运行库,防止独立工具子目录对全局 CMAKE_*_FLAGS 的修改泄漏到 core。
    set(CMAKE_C_FLAGS_DEBUG               "${CMAKE_C_FLAGS_DEBUG} /MDd")
    set(CMAKE_CXX_FLAGS_DEBUG             "${CMAKE_CXX_FLAGS_DEBUG} /MDd")
    set(CMAKE_C_FLAGS_RELEASE             "${CMAKE_C_FLAGS_RELEASE} /MD")
    set(CMAKE_CXX_FLAGS_RELEASE           "${CMAKE_CXX_FLAGS_RELEASE} /MD")
    set(CMAKE_C_FLAGS_RELEASE             "${CMAKE_C_FLAGS_RELEASE} /Zi")
    set(CMAKE_CXX_FLAGS_RELEASE           "${CMAKE_CXX_FLAGS_RELEASE} /Zi")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE    "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
    set(CMAKE_SHARED_LINKER_FLAGS_RELEASE "${CMAKE_SHARED_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
endif()

include_directories(source/external)
include_directories(source/external/glm)
include_directories(source/external/webgpu/include)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(CMAKE_GENERATOR_PLATFORM)
    set(PLATFORM_SUFFIX "${CMAKE_GENERATOR_PLATFORM}")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(PLATFORM_SUFFIX "x64")
else()
    set(PLATFORM_SUFFIX "x86")
endif()


if(WIN32)
    # Windows 保持原有输出布局，避免影响现有部署/调试脚本
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY  ${CMAKE_SOURCE_DIR}/bin/$<PLATFORM_ID>$<CONFIG>${PLATFORM_SUFFIX})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY  ${CMAKE_SOURCE_DIR}/lib/$<PLATFORM_ID>$<CONFIG>${PLATFORM_SUFFIX})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY  ${CMAKE_SOURCE_DIR}/lib/$<PLATFORM_ID>$<CONFIG>${PLATFORM_SUFFIX})
else()
    # Linux/WSL2：与 Windows 采用相同的 <Platform><Config><Arch> 命名并输出到源码树 bin/，
    # 例如 bin/LinuxDebugx64、bin/LinuxReleasex64。
    # 可执行文件与 libcore.so 同目录，CMake 自动设置 RPATH，GDB 直接运行即可。
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY  ${CMAKE_SOURCE_DIR}/bin/$<PLATFORM_ID>$<CONFIG>${PLATFORM_SUFFIX})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY  ${CMAKE_SOURCE_DIR}/bin/$<PLATFORM_ID>$<CONFIG>${PLATFORM_SUFFIX})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY  ${CMAKE_SOURCE_DIR}/bin/$<PLATFORM_ID>$<CONFIG>${PLATFORM_SUFFIX})
    add_compile_definitions(POSIX LINUX)
    set(CMAKE_INSTALL_RPATH "$ORIGIN")
    set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
endif()

# 包含子项目。
add_subdirectory ("source")




