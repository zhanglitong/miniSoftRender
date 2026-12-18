set(TARGET_NAME test.tool.optimize)

file(GLOB_RECURSE HEADER_FILES *.h *.hpp)
file(GLOB_RECURSE SOURCE_FILES *.c *.cc *.cpp)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${HEADER_FILES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${SOURCE_FILES})

add_executable(${TARGET_NAME}
		${HEADER_FILES}
		${SOURCE_FILES}
		${CMAKE_CURRENT_SOURCE_DIR}/../../tools/tool.optimize/FEModelOptimizer.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/../../tools/tool.optimize/FEModelOptimizer.hpp
)

if(UNIX)
    target_compile_definitions(${TARGET_NAME} PRIVATE -DPOSIX -DLINUX)
endif()

target_compile_definitions(${TARGET_NAME} PRIVATE -DNOMINMAX -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS)

set_target_properties(${TARGET_NAME} PROPERTIES FOLDER "test")

target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/tool.optimize)

target_link_libraries(${TARGET_NAME} core)

add_test(NAME ${TARGET_NAME} COMMAND ${TARGET_NAME})
