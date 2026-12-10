// vec.h 依赖 parallel.h 中的 autoPolicy/copy/fill,必须先包含。
#include "FEParallel.h"

#include "FETArray.h"
#include "FETArrayView.h"

#include <cstddef>
#include <utility>
#include <vector>

#include "unit_test.hpp"

namespace
{
    /// <summary>
    /// 校验 FETArray 的构造方式(size / 填充值 / std::vector)。
    /// </summary>
    void TestConstruction()
    {
        FE::FETArray<int> empty;
        CHECK(empty.size() == 0, "FETArray 默认构造为空");
        CHECK(empty.capacity() == 0, "FETArray 默认构造容量为 0");
        CHECK(empty.empty(), "FETArray 默认构造 empty() 为真");
        CHECK(empty.begin() == empty.end(), "FETArray 默认构造 begin == end");

        FE::FETArray<int> sized(4);
        CHECK(sized.size() == 4, "FETArray(size) 尺寸正确");
        CHECK(sized.capacity() == 4, "FETArray(size) 容量为请求值");
        sized[0] = 11;
        sized[3] = 44;
        CHECK(sized[0] == 11 && sized[3] == 44, "FETArray(size) 可写入元素");

        FE::FETArray<int> filled(5, 7);
        CHECK(filled.size() == 5, "FETArray(size,val) 尺寸正确");
        bool allSeven = true;
        for (int value : filled)
            allSeven = allSeven && value == 7;
        CHECK(allSeven, "FETArray(size,val) 全部填充为 val");

        const std::vector<int> source = {1, 2, 3, 4};
        FE::FETArray<int>  fromVector(source);
        CHECK(fromVector.size() == source.size(), "FETArray(std::vector) 尺寸正确");
        CHECK(fromVector[0] == 1 && fromVector[2] == 3 && fromVector[3] == 4,
              "FETArray(std::vector) 元素正确");

        FE::FETArray<FE::vec3> vecs(2, FE::vec3(1.0, 2.0, 3.0));
        CHECK(vecs.size() == 2 && vecs[1].z == 3.0, "FETArray<vec3> 填充构造正确");
    }

    /// <summary>
    /// 校验 FETArray 的拷贝/移动语义与 swap。
    /// </summary>
    void TestCopyMove()
    {
        FE::FETArray<int> origin(3, 9);
        origin[1] = 42;

        FE::FETArray<int> copied(origin);
        CHECK(copied.size() == 3 && copied[1] == 42, "FETArray 拷贝构造数据一致");
        copied[1] = -1;
        CHECK(origin[1] == 42, "FETArray 拷贝构造后互不影响");

        FE::FETArray<int> assigned;
        assigned = origin;
        CHECK(assigned.size() == 3 && assigned[1] == 42, "FETArray 拷贝赋值数据一致");

        FE::FETArray<int> moved(std::move(copied));
        CHECK(moved.size() == 3 && moved[1] == -1, "FETArray 移动构造接管数据");
        CHECK(copied.size() == 0 && copied.capacity() == 0, "FETArray 移动构造后源对象清空");

        FE::FETArray<int> moveAssigned;
        moveAssigned = std::move(moved);
        CHECK(moveAssigned.size() == 3 && moveAssigned[1] == -1, "FETArray 移动赋值接管数据");
        CHECK(moved.size() == 0, "FETArray 移动赋值后源对象清空");

        FE::FETArray<int> lhs(2, 1);
        FE::FETArray<int> rhs(3, 2);
        lhs.swap(rhs);
        CHECK(lhs.size() == 3 && lhs[0] == 2, "FETArray swap 后 lhs 正确");
        CHECK(rhs.size() == 2 && rhs[0] == 1, "FETArray swap 后 rhs 正确");
    }

    /// <summary>
    /// 校验 FETArray 的容量管理:reserve/resize/extend/pop_back/clear/shrink_to_fit。
    /// </summary>
    void TestCapacity()
    {
        FE::FETArray<int> array(2, 5);
        array.reserve(16);
        CHECK(array.capacity() >= 16, "FETArray reserve 提升容量");
        CHECK(array.size() == 2, "FETArray reserve 不改变尺寸");

        array.resize(5, 8);
        CHECK(array.size() == 5, "FETArray resize 扩大尺寸");
        CHECK(array[4] == 8 && array[0] == 5, "FETArray resize 用 val 填充新元素");

        array.resize(1);
        CHECK(array.size() == 1, "FETArray resize 缩小尺寸");
        CHECK(array.capacity() == 1, "FETArray resize 大幅缩小时收缩容量");

        array.extend(3);
        CHECK(array.size() == 4, "FETArray extend 增加尺寸");
        CHECK(array.capacity() >= 4, "FETArray extend 保证容量");

        array.pop_back();
        CHECK(array.size() == 3, "FETArray pop_back 减少尺寸");

        array.clear();
        CHECK(array.size() == 0 && array.capacity() == 0, "FETArray clear 默认收缩");

        FE::FETArray<int> growing;
        for (int i = 0; i < 200; ++i)
            growing.push_back(i);
        CHECK(growing.size() == 200, "FETArray push_back 尺寸正确");
        CHECK(growing.capacity() >= 200, "FETArray push_back 自动扩容");
        CHECK(growing[0] == 0 && growing[199] == 199, "FETArray push_back 元素顺序正确");

        growing.shrink_to_fit();
        CHECK(growing.capacity() == growing.size(), "FETArray shrink_to_fit 容量等于尺寸");

        growing.clear(false);
        CHECK(growing.size() == 0 && growing.capacity() == 200, "FETArray clear(false) 保留容量");
    }

    /// <summary>
    /// 校验 FETArray 的元素访问与迭代器。
    /// </summary>
    void TestAccessAndIterators()
    {
        FE::FETArray<int> array(4);
        for (int i = 0; i < 4; ++i)
            array[i] = i * 10;

        CHECK(array.front() == 0 && array.back() == 30, "FETArray front/back 正确");
        CHECK(array[2] == 20, "FETArray operator[] 读取正确");
        CHECK(array.end() - array.begin() == 4, "FETArray begin/end 迭代器差值等于尺寸");

        int sum = 0;
        for (int value : array)
            sum += value;
        CHECK(sum == 60, "FETArray 范围 for 遍历正确");

        array.front() = -5;
        array.back()  = 55;
        CHECK(array[0] == -5 && array[3] == 55, "FETArray 非常量 front/back 可写");

        const FE::FETArray<int>& constRef = array;
        CHECK(constRef[1] == 10 && constRef.front() == -5, "FETArray const 访问正确");
        CHECK(constRef.end() - constRef.begin() == 4, "FETArray const 迭代器差值正确");
    }

    /// <summary>
    /// 校验 FETArray/FETArrayView 的子视图与视图语义。
    /// </summary>
    void TestViews()
    {
        FE::FETArray<int> array(5);
        for (int i = 0; i < 5; ++i)
            array[i] = i + 1;

        FE::FETArrayView<int> view = array.view(1, 3);
        CHECK(view.size() == 3, "FETArray::view 子视图尺寸正确");
        CHECK(view[0] == 2 && view[2] == 4, "FETArray::view 子视图元素正确");
        CHECK(view.data() == &array[1], "FETArray::view 指向原缓冲区");

        view[0] = 20;
        CHECK(array[1] == 20, "FETArray::view 写入反映到原数组");

        const FE::FETArray<int>& constRef = array;
        FE::FETArrayView<const int> cview = constRef.view(2, 2);
        CHECK(cview.size() == 2 && cview[0] == 3 && cview[1] == 4, "FETArray const view 正确");

        FE::FETArrayView<int> full = array.view();
        CHECK(full.size() == array.size() && full.data() == array.data(), "FETArray view() 覆盖全部");

        FE::FETArrayView<int> converted = array;
        CHECK(converted.size() == 5 && converted[4] == 5, "FETArray 隐式转换为 FETArrayView");

        FE::FETArrayView<int> copyView(converted);
        CHECK(copyView.data() == converted.data() && copyView.size() == converted.size(),
              "FETArrayView 拷贝构造");

        FE::FETArrayView<int> assignedView;
        assignedView = converted;
        CHECK(assignedView.data() == converted.data() && assignedView.size() == converted.size(),
              "FETArrayView 拷贝赋值");
    }

    /// <summary>
    /// 校验 FETArrayView 直接构造及空容器边界。
    /// </summary>
    void TestArrayViewAndEdges()
    {
        std::vector<int> source = {4, 5, 6, 7};
        FE::FETArrayView<const int> fromVector(source);
        CHECK(fromVector.size() == source.size(), "FETArrayView(std::vector) 尺寸正确");
        CHECK(fromVector[0] == 4 && fromVector[3] == 7, "FETArrayView(std::vector) 元素正确");
        CHECK(fromVector.begin() + 2 == fromVector.end() - 2, "FETArrayView 迭代器运算正确");

        FE::FETArrayView<int> raw(source.data(), 2);
        CHECK(raw.size() == 2 && raw.front() == 4 && raw.back() == 5, "FETArrayView(ptr,size) 正确");

        const std::vector<int> emptyVector;
        FE::FETArrayView<const int> emptyView(emptyVector);
        CHECK(emptyView.empty() && emptyView.size() == 0, "FETArrayView 空 vector 尺寸为 0");

        FE::FETArrayView<int> defaultView;
        CHECK(defaultView.empty() && defaultView.data() == nullptr, "FETArrayView 默认构造为空");

        FE::FETArray<int> emptyArray;
        CHECK(emptyArray.begin() == emptyArray.end(), "空 FETArray begin == end");
    }
} // namespace

/// <summary>
/// 执行容器(FETArray / FETArrayView)全部单元测试。
/// </summary>
void run_container_tests()
{
    TestConstruction();
    TestCopyMove();
    TestCapacity();
    TestAccessAndIterators();
    TestViews();
    TestArrayViewAndEdges();
}
