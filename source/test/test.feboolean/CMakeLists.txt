# ===== FEBoolean 单元测试 =====
# 本工程分两部分:
#   1) 差分测试:"替换 glm 前/后"等价性
#      cases.cpp 同一份用例分别链接:
#        - test.feboolean.cases      : 移植版 FEBoolean(数学层 glm::dvecN)
#        - test.feboolean.cases.ref  : 基准版 wizBoolean(数学层 la::vec,替换 glm 前)
#      compare.ps1 运行两个可执行并逐项比较数值/拓扑,超过容差即失败。
#   2) 内部单元测试:test.feboolean.unit
#      直接包含 FEBoolean 私有头(parallel.h/hashtable.h/sor.h/quickhull.h 等),
#      覆盖容器、并行算法、哈希、稀疏索引、SOR 求解、quickhull 等内部模块。
set(TARGET_NAME test.feboolean)

set(FEBOOLEAN_REF_DIR "E:/work/wizplayercmake/wizBoolean"
    CACHE PATH "基准版 wizBoolean(替换 glm 前,la 数学层)源码根目录;不存在时自动跳过差分测试")

set(FEBOOLEAN_TEST_DEFS NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)

# ---------- 差分测试:移植版(glm) ----------
add_executable(${TARGET_NAME}.cases cases.cpp)
target_link_libraries(${TARGET_NAME}.cases PRIVATE FEBoolean)
target_compile_definitions(${TARGET_NAME}.cases PRIVATE ${FEBOOLEAN_TEST_DEFS})
set_target_properties(${TARGET_NAME}.cases PROPERTIES FOLDER "test")
add_test(NAME ${TARGET_NAME}.cases COMMAND ${TARGET_NAME}.cases)

# ---------- 差分测试:基准版(替换 glm 前) ----------
if(EXISTS "${FEBOOLEAN_REF_DIR}/manifold/src/boolean.cpp")
    set(FEBOOLEAN_REF_SRC "${FEBOOLEAN_REF_DIR}/manifold/src")
    set(FEBOOLEAN_REF_INC "${FEBOOLEAN_REF_DIR}/manifold/include")

    add_library(feboolean.reference STATIC
        ${FEBOOLEAN_REF_SRC}/boolean.cpp
        ${FEBOOLEAN_REF_SRC}/CsgNode.cpp
        ${FEBOOLEAN_REF_SRC}/impl.cpp
        ${FEBOOLEAN_REF_SRC}/manifold.cpp
        ${FEBOOLEAN_REF_SRC}/properties.cpp
        ${FEBOOLEAN_REF_SRC}/quickhull.cpp
        ${FEBOOLEAN_REF_SRC}/smoothing.cpp
        ${FEBOOLEAN_REF_SRC}/subdivision.cpp
    )
    target_include_directories(feboolean.reference PUBLIC ${FEBOOLEAN_REF_INC})
    target_compile_definitions(feboolean.reference PUBLIC MANIFOLD_PAR=-1)
    target_compile_definitions(feboolean.reference PRIVATE
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
        _USE_MATH_DEFINES)
    if(MSVC)
        # 基准版属第三方代码,不做告警治理(/w 无法穿透 STL 头的 _STL_WARNING_LEVEL,再补 /wd4267)
        target_compile_options(feboolean.reference PRIVATE /w /wd4267 "-utf-8")
    endif()
    set_target_properties(feboolean.reference PROPERTIES FOLDER "test")

    add_executable(${TARGET_NAME}.cases.ref cases.cpp)
    target_link_libraries(${TARGET_NAME}.cases.ref PRIVATE feboolean.reference)
    # 基准版头文件位于 manifold/include/manifold/manifold.h;cases.cpp 按 FEBOOLEAN_REF
    # 条件包含(移植版 FEManifold.h / 基准版 manifold.h),基准版再补一条内层目录
    target_include_directories(${TARGET_NAME}.cases.ref PRIVATE ${FEBOOLEAN_REF_INC}/manifold)
    # 基准版公开命名空间为 manifold,移植版为 FE;用例据此切换 using namespace
    target_compile_definitions(${TARGET_NAME}.cases.ref PRIVATE ${FEBOOLEAN_TEST_DEFS} FEBOOLEAN_REF)
    set_target_properties(${TARGET_NAME}.cases.ref PROPERTIES FOLDER "test")
    add_test(NAME ${TARGET_NAME}.cases.ref COMMAND ${TARGET_NAME}.cases.ref)

    add_test(NAME ${TARGET_NAME}.diff
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File "${CMAKE_CURRENT_SOURCE_DIR}/compare.ps1"
                     -Ported "$<TARGET_FILE:${TARGET_NAME}.cases>"
                     -Reference "$<TARGET_FILE:${TARGET_NAME}.cases.ref>")
endif()

# ---------- 内部单元测试(仅移植版) ----------
add_executable(${TARGET_NAME}.unit
    unit_main.cpp
    unit_math.cpp
    unit_container.cpp
    unit_parallel.cpp
    unit_algo.cpp
    unit_public.cpp
)
target_link_libraries(${TARGET_NAME}.unit PRIVATE FEBoolean)
target_include_directories(${TARGET_NAME}.unit PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../external/FEBoolean/src")
target_compile_definitions(${TARGET_NAME}.unit PRIVATE ${FEBOOLEAN_TEST_DEFS})
if(MSVC)
    # FEBoolean 内部头(shared.h 等)沿用 int 承接 size_t 计数,库自身已用 /wd4267 抑制;
    # 单元测试直接实例化这些模板,同样豁免,避免第三方实现噪声掩盖测试代码本身的告警
    target_compile_options(${TARGET_NAME}.unit PRIVATE /wd4267)
endif()
set_target_properties(${TARGET_NAME}.unit PROPERTIES FOLDER "test")
add_test(NAME ${TARGET_NAME}.unit COMMAND ${TARGET_NAME}.unit)
