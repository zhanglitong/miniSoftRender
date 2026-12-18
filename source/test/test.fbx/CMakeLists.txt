set(TARGET_NAME test.fbx)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)
list(FILTER SOURCE_FILES EXCLUDE REGEX "(dump|json|scene|scene_test)\\.cpp$")

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

add_executable(${TARGET_NAME}
		${HEADER_FILES}
		${SOURCE_FILES}
		${CMAKE_CURRENT_SOURCE_DIR}/../../core/fileFormat/model/fbx/FEFbxBinary.cpp
)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

target_compile_definitions(${TARGET_NAME} PRIVATE -DFE_API= -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")
target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../inc)
add_test(NAME ${TARGET_NAME} COMMAND ${TARGET_NAME})

add_executable(fbx.inspect dump.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/../../core/fileFormat/model/fbx/FEFbxBinary.cpp
)
target_compile_definitions(fbx.inspect PRIVATE -DFE_API= -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(fbx.inspect PROPERTIES FOLDER "test")
target_include_directories(fbx.inspect PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../inc)

add_executable(fbx.dumpjson json.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/../../core/fileFormat/model/fbx/FEFbxBinary.cpp
)
target_compile_definitions(fbx.dumpjson PRIVATE -DFE_API= -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(fbx.dumpjson PROPERTIES FOLDER "test")
target_include_directories(fbx.dumpjson PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../inc)

add_executable(fbx.scene scene.cpp)
target_compile_definitions(fbx.scene PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(fbx.scene PROPERTIES FOLDER "test")
target_link_libraries(fbx.scene core)

add_executable(test.fbx.scene scene_test.cpp)
target_compile_definitions(test.fbx.scene PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)
set_target_properties(test.fbx.scene PROPERTIES FOLDER "test")
target_include_directories(test.fbx.scene PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../inc)
target_link_libraries(test.fbx.scene core)
add_test(NAME test.fbx.scene COMMAND test.fbx.scene)
