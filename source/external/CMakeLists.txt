# ===== licensecc（三方库，静态库形式）=====
# 源码来自 D:\study\licensecc（BSD），以三方库方式拷贝到 source/external/licensecc。
# 上游 CMakeLists 在 configure 阶段依赖 lccgen（需要 Boost）生成项目属性头与密钥，
# 本机构建环境没有 Boost，因此这里直接编译客户端校验所需源码；
# projects/miniSoftRender/include/licensecc/miniSoftRender/{licensecc_properties.h,public_key.h}
# 为手工维护的等价产物（私钥只保存在 server/config/license_private_key.pem）。

set(LCC_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/licensecc)
set(LCC_PROJECT_INCLUDE ${LCC_ROOT}/projects/miniSoftRender/include/licensecc/miniSoftRender)

set(LCC_SOURCES
    # 顶层 API
    ${LCC_ROOT}/src/library/license.cpp
    ${LCC_ROOT}/src/library/Licensecc.cpp
    ${LCC_ROOT}/src/library/LicenseParser.cpp
    # limits
    ${LCC_ROOT}/src/library/limits/date_verifier.cpp
    ${LCC_ROOT}/src/library/limits/limit_verifiers.cpp
    ${LCC_ROOT}/src/library/limits/license_verifier.cpp
    # ini（SimpleIni 依赖的编码转换）
    ${LCC_ROOT}/src/library/ini/ConvertUTF.cpp
    # base
    ${LCC_ROOT}/src/library/base/EventRegistry.cpp
    ${LCC_ROOT}/src/library/base/file_utils.cpp
    ${LCC_ROOT}/src/library/base/string_utils.cpp
    ${LCC_ROOT}/src/library/base/base64.cpp
    ${LCC_ROOT}/src/library/base/logger.cpp
    # hw_identifier
    ${LCC_ROOT}/src/library/hw_identifier/hw_identifier_facade.cpp
    ${LCC_ROOT}/src/library/hw_identifier/identification_strategy.cpp
    ${LCC_ROOT}/src/library/hw_identifier/hw_identifier.cpp
    ${LCC_ROOT}/src/library/hw_identifier/default_strategy.cpp
    ${LCC_ROOT}/src/library/hw_identifier/ethernet.cpp
    ${LCC_ROOT}/src/library/hw_identifier/disk_strategy.cpp
    ${LCC_ROOT}/src/library/hw_identifier/cpu_strategy.cpp
    ${LCC_ROOT}/src/library/hw_identifier/system_id_strategy.cpp
    # locate
    ${LCC_ROOT}/src/library/locate/LocatorFactory.cpp
    ${LCC_ROOT}/src/library/locate/LocatorStrategy.cpp
    ${LCC_ROOT}/src/library/locate/FoundLicenseCursor.cpp
    ${LCC_ROOT}/src/library/locate/ApplicationFolder.cpp
    ${LCC_ROOT}/src/library/locate/EnvironmentVarLocation.cpp
    ${LCC_ROOT}/src/library/locate/EnvironmentVarData.cpp
    ${LCC_ROOT}/src/library/locate/ExternalDefinition.cpp
    # os（平台相关）
    ${LCC_ROOT}/src/library/os/os_common.cpp
    ${LCC_ROOT}/src/library/os/execution_environment_common.cpp
)

if(WIN32)
    # Windows 使用 BCrypt，不依赖 OpenSSL
    list(APPEND LCC_SOURCES
        ${LCC_ROOT}/src/library/os/windows/os_win.cpp
        ${LCC_ROOT}/src/library/os/windows/network.cpp
        ${LCC_ROOT}/src/library/os/windows/cpu_info.cpp
        ${LCC_ROOT}/src/library/os/windows/board_info.cpp
        ${LCC_ROOT}/src/library/os/windows/execution_environment.cpp
        ${LCC_ROOT}/src/library/os/windows/signature_verifier.cpp)
else()
    # Linux/WSL2 使用 OpenSSL 验签 + POSIX 硬件标识
    find_package(OpenSSL REQUIRED)
    list(APPEND LCC_SOURCES
        ${LCC_ROOT}/src/library/os/openssl/signature_verifier.cpp
        ${LCC_ROOT}/src/library/os/linux/execution_environment.cpp
        ${LCC_ROOT}/src/library/os/linux/cpu_info.cpp
        ${LCC_ROOT}/src/library/os/linux/board_info.cpp
        ${LCC_ROOT}/src/library/os/linux/network.cpp
        ${LCC_ROOT}/src/library/os/linux/os_linux.cpp)
endif()

add_library(licensecc STATIC ${LCC_SOURCES})
add_library(licensecc::licensecc ALIAS licensecc)

target_include_directories(licensecc
    PUBLIC
        ${LCC_ROOT}/include
        ${LCC_PROJECT_INCLUDE})

if(MSVC)
    # 三方代码不在本仓库代码规范内，关闭其告警
    target_compile_options(licensecc PRIVATE /w)
    target_compile_definitions(licensecc PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(licensecc PUBLIC bcrypt crypt32 ws2_32 iphlpapi advapi32)
elseif(WIN32)
    target_link_libraries(licensecc PUBLIC bcrypt crypt32 ws2_32 iphlpapi advapi32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(licensecc PUBLIC OpenSSL::Crypto Threads::Threads ${CMAKE_DL_LIBS})
endif()

set_target_properties(licensecc PROPERTIES
    FOLDER "3rdparty/licensecc"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON)

# FEPKUNPack 以 /MT 独立运行库构建(见 tools/FEPKUNPack/CMakeLists.txt),
# 不能直接链接默认 /MD 的 licensecc;这里导出源码列表,由该目标自行编入
set_property(GLOBAL PROPERTY LCC_SOURCES "${LCC_SOURCES}")

# ===== WebView2 SDK（微软，内嵌 Edge/Chromium 页面）=====
# 头文件与 x64 静态 Loader 来自 Microsoft.Web.WebView2 NuGet 包；
# 运行时依赖系统已安装的 WebView2 Runtime（Win10/11 通常随 Edge 存在）。
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    add_library(webview2 INTERFACE)
    target_include_directories(webview2 INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/webview2/include)
    target_link_libraries(webview2 INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/webview2/lib/x64/WebView2LoaderStatic.lib
        version)
    set_target_properties(webview2 PROPERTIES FOLDER "3rdparty/webview2")
endif()
