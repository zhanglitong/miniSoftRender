# ===== FEBoolean:基于 manifold 的布尔运算库 =====
# 源码移植自 wizBoolean(manifold 裁剪版),数学库已统一为系统 glm;
# 对外由 core 的 FEMeshBoolean 工具类提供 FEMesh 级布尔运算。
set(FEBOOLEAN_INC_DIR       ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(FEBOOLEAN_SRC_DIR       ${CMAKE_CURRENT_SOURCE_DIR}/src)

set(FEBOOLEAN_HEADERS
    ${FEBOOLEAN_INC_DIR}/FECommon.h
    ${FEBOOLEAN_INC_DIR}/FEManifold.h
    ${FEBOOLEAN_INC_DIR}/FEOptionalAssert.h
    ${FEBOOLEAN_INC_DIR}/FEPolyVert.h
    ${FEBOOLEAN_INC_DIR}/FETArray.h
    ${FEBOOLEAN_INC_DIR}/FETArrayView.h

    ${FEBOOLEAN_SRC_DIR}/FEBoolean3.h
    ${FEBOOLEAN_SRC_DIR}/FECollider.h
    ${FEBOOLEAN_SRC_DIR}/FECsgNode.h
    ${FEBOOLEAN_SRC_DIR}/FEHashTable.h
    ${FEBOOLEAN_SRC_DIR}/FEImpl.h
    ${FEBOOLEAN_SRC_DIR}/FEParallel.h
    ${FEBOOLEAN_SRC_DIR}/FEQuickHull.h
    ${FEBOOLEAN_SRC_DIR}/FEShared.h
    ${FEBOOLEAN_SRC_DIR}/FESor.h
    ${FEBOOLEAN_SRC_DIR}/FESparseIndices.h
    ${FEBOOLEAN_SRC_DIR}/FESVDSet.h
    ${FEBOOLEAN_SRC_DIR}/FEUtils.h
)

set(FEBOOLEAN_SOURCES
    ${FEBOOLEAN_SRC_DIR}/FEBoolean.cpp
    ${FEBOOLEAN_SRC_DIR}/FECsgNode.cpp
    ${FEBOOLEAN_SRC_DIR}/FEImpl.cpp
    ${FEBOOLEAN_SRC_DIR}/FEManifold.cpp
    ${FEBOOLEAN_SRC_DIR}/FEProperties.cpp
    ${FEBOOLEAN_SRC_DIR}/FEQuickHull.cpp
    ${FEBOOLEAN_SRC_DIR}/FESmoothing.cpp
    ${FEBOOLEAN_SRC_DIR}/FESubdivision.cpp
)

add_library(FEBoolean STATIC
            ${FEBOOLEAN_HEADERS}
            ${FEBOOLEAN_SOURCES}
)

target_include_directories(FEBoolean PUBLIC ${FEBOOLEAN_INC_DIR})

# 该版本 manifold 不使用 TBB / std::execution,MANIFOLD_PAR=-1 走串行分支
target_compile_definitions(FEBoolean PUBLIC MANIFOLD_PAR=-1)
# 使用 glm 的四元数扩展(gtx/quaternion)
target_compile_definitions(FEBoolean PRIVATE GLM_ENABLE_EXPERIMENTAL)

if(MSVC)
    # 三方代码不在本仓库代码规范内,关闭其告警。
    # /w 只能把告警级别降到 0,而 MSVC STL 头文件会 #pragma warning(push, _STL_WARNING_LEVEL)
    # 把级别重新抬回 /W4,导致 std::for_each / std::iota / std::copy_if 等模板内部
    # 的 C4267(size_t -> int) 仍然刷屏;必须用 /wd4267 逐条关闭才能穿透 pragma。
    target_compile_options(FEBoolean PRIVATE /w /wd4267)
    target_compile_definitions(FEBoolean PRIVATE
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
        _USE_MATH_DEFINES)
endif()

set_target_properties(FEBoolean PROPERTIES
    FOLDER "3rdparty/FEBoolean"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON)
