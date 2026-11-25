set(TARGET_NAME test.license)

add_executable(${TARGET_NAME}
    main.cpp
)

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")

# 仅依赖 licensecc 静态库，不依赖引擎 core
target_link_libraries(${TARGET_NAME} licensecc)

add_test(NAME ${TARGET_NAME}.identify COMMAND ${TARGET_NAME} --id)
