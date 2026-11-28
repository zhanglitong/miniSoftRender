set(TARGET_NAME license.client)

add_library(${TARGET_NAME} STATIC
        license_client.cpp
        license_client.h
)

target_include_directories(${TARGET_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

if(WIN32)
    target_link_libraries(${TARGET_NAME} PUBLIC licensecc PRIVATE winhttp shell32 advapi32)
endif()

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "tools")
