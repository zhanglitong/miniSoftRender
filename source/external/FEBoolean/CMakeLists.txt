# ===== FEBoolean:基于 manifold 的布尔运算库 =====
# 源码移植自 wizBoolean(manifold 裁剪版),数学库已统一为系统 glm;
# 对外由 core 的 FEMeshBoolean 工具类提供 FEMesh 级布尔运算。
set(FEBOOLEAN_MANIFOLD_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/manifold)
set(FEBOOLEAN_INC_DIR       ${FEBOOLEAN_MANIFOLD_ROOT}/include)
set(FEBOOLEAN_SRC_DIR       ${FEBOOLEAN_MANIFOLD_ROOT}/src)

set(FEBOOLEAN_HEADERS
    ${FEBOOLEAN_INC_DIR}/manifold/common.h
    ${FEBOOLEAN_INC_DIR}/manifold/manifold.h
    ${FEBOOLEAN_INC_DIR}/manifold/optional_assert.h
    ${FEBOOLEAN_INC_DIR}/manifold/polygon.h
    ${FEBOOLEAN_INC_DIR}/manifold/vec.h
    ${FEBOOLEAN_INC_DIR}/manifold/vec_view.h

    ${FEBOOLEAN_SRC_DIR}/boolean3.h
    ${FEBOOLEAN_SRC_DIR}/collider.h
    ${FEBOOLEAN_SRC_DIR}/CsgNode.h
    ${FEBOOLEAN_SRC_DIR}/hashtable.h
    ${FEBOOLEAN_SRC_DIR}/impl.h
    ${FEBOOLEAN_SRC_DIR}/parallel.h
    ${FEBOOLEAN_SRC_DIR}/quickhull.h
    ${FEBOOLEAN_SRC_DIR}/shared.h
    ${FEBOOLEAN_SRC_DIR}/sor.h
    ${FEBOOLEAN_SRC_DIR}/sparse.h
    ${FEBOOLEAN_SRC_DIR}/svd.h
    ${FEBOOLEAN_SRC_DIR}/utils.h
)

set(FEBOOLEAN_SOURCES
    ${FEBOOLEAN_SRC_DIR}/boolean.cpp
    ${FEBOOLEAN_SRC_DIR}/CsgNode.cpp
    ${FEBOOLEAN_SRC_DIR}/impl.cpp
    ${FEBOOLEAN_SRC_DIR}/manifold.cpp
    ${FEBOOLEAN_SRC_DIR}/properties.cpp
    ${FEBOOLEAN_SRC_DIR}/quickhull.cpp
    ${FEBOOLEAN_SRC_DIR}/smoothing.cpp
    ${FEBOOLEAN_SRC_DIR}/subdivision.cpp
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
