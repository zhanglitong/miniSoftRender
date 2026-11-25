set(TARGET_NAME license.launcher)

add_executable(${TARGET_NAME}
    main.cpp
)

target_compile_definitions(${TARGET_NAME} PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "tools")

# 静态链接 licensecc（客户端校验），WinHTTP 访问授权服务
target_link_libraries(${TARGET_NAME} licensecc winhttp shell32)
