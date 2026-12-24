add_subdirectory ("rs.vulkan")
if(FE_ENABLE_WEBGPU)
    add_subdirectory ("rs.webgpu")
else()
    # Linux/WSL2 缺少 wgpu_native 预编译库；提供最小插件桩，
    # 使 USING_PLUGIN(rs_webgpu) 与 100+ 个目标中的 rs.webgpu 链接声明无需改动
    set(_FE_WEBGPU_STUB_CPP "${CMAKE_CURRENT_BINARY_DIR}/rs_webgpu_stub.cpp")
    file(WRITE "${_FE_WEBGPU_STUB_CPP}"
        "#include \"FEDefine.h\"\nuint loadPlugin_rs_webgpu() { return 0; }\n")
    add_library(rs.webgpu.stub STATIC "${_FE_WEBGPU_STUB_CPP}")
    target_include_directories(rs.webgpu.stub PUBLIC ${CMAKE_SOURCE_DIR}/source/inc)
    add_library(rs.webgpu INTERFACE)
    target_link_libraries(rs.webgpu INTERFACE rs.webgpu.stub)
endif()
add_subdirectory ("rs.software")
