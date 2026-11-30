// vec.h 依赖 parallel.h 中的 autoPolicy/copy/fill,必须先包含。
#include "parallel.h"

#include "manifold/vec.h"
#include "manifold/vec_view.h"

#include <cstddef>
#include <utility>
#include <vector>

#include "unit_test.hpp"

namespace
{
    /// <summary>
    /// 校验 TArray 的构造方式(size / 填充值 / std::vector)。
    /// </summary>
    void TestConstruction()
    {
        manifold::TArray<int> empty;
        CHECK(empty.size() == 0, "TArray 默认构造为空");
        CHECK(empty.capacity() == 0, "TArray 默认构造容量为 0");
        CHECK(empty.empty(), "TArray 默认构造 empty() 为真");
        CHECK(empty.begin() == empty.end(), "TArray 默认构造 begin == end");

        manifold::TArray<int> sized(4);
        CHECK(sized.size() == 4, "TArray(size) 尺寸正确");
        CHECK(sized.capacity() == 4, "TArray(size) 容量为请求值");
        sized[0] = 11;
        sized[3] = 44;
        CHECK(sized[0] == 11 && sized[3] == 44, "TArray(size) 可写入元素");

        manifold::TArray<int> filled(5, 7);
        CHECK(filled.size() == 5, "TArray(size,val) 尺寸正确");
        bool allSeven = true;
        for (int value : filled)
            allSeven = allSeven && value == 7;
        CHECK(allSeven, "TArray(size,val) 全部填充为 val");

        const std::vector<int> source = {1, 2, 3, 4};
        manifold::TArray<int>  fromVector(source);
        CHECK(fromVector.size() == source.size(), "TArray(std::vector) 尺寸正确");
        CHECK(fromVector[0] == 1 && fromVector[2] == 3 && fromVector[3] == 4,
              "TArray(std::vector) 元素正确");

        manifold::TArray<manifold::vec3> vecs(2, manifold::vec3(1.0, 2.0, 3.0));
        CHECK(vecs.size() == 2 && vecs[1].z == 3.0, "TArray<vec3> 填充构造正确");
    }

    /// <summary>
    /// 校验 TArray 的拷贝/移动语义与 swap。
    /// </summary>
    void TestCopyMove()
    {
        manifold::TArray<int> origin(3, 9);
        origin[1] = 42;

        manifold::TArray<int> copied(origin);
        CHECK(copied.size() == 3 && copied[1] == 42, "TArray 拷贝构造数据一致");
        copied[1] = -1;
        CHECK(origin[1] == 42, "TArray 拷贝构造后互不影响");

        manifold::TArray<int> assigned;
        assigned = origin;
        CHECK(assigned.size() == 3 && assigned[1] == 42, "TArray 拷贝赋值数据一致");

        manifold::TArray<int> moved(std::move(copied));
        CHECK(moved.size() == 3 && moved[1] == -1, "TArray 移动构造接管数据");
        CHECK(copied.size() == 0 && copied.capacity() == 0, "TArray 移动构造后源对象清空");

        manifold::TArray<int> moveAssigned;
        moveAssigned = std::move(moved);
        CHECK(moveAssigned.size() == 3 && moveAssigned[1] == -1, "TArray 移动赋值接管数据");
        CHECK(moved.size() == 0, "TArray 移动赋值后源对象清空");

        manifold::TArray<int> lhs(2, 1);
        manifold::TArray<int> rhs(3, 2);
        lhs.swap(rhs);
        CHECK(lhs.size() == 3 && lhs[0] == 2, "TArray swap 后 lhs 正确");
        CHECK(rhs.size() == 2 && rhs[0] == 1, "TArray swap 后 rhs 正确");
    }

    /// <summary>
    /// 校验 TArray 的容量管理:reserve/resize/extend/pop_back/clear/shrink_to_fit。
    /// </summary>
    void TestCapacity()
    {
        manifold::TArray<int> array(2, 5);
        array.reserve(16);
        CHECK(array.capacity() >= 16, "TArray reserve 提升容量");
        CHECK(array.size() == 2, "TArray reserve 不改变尺寸");

        array.resize(5, 8);
        CHECK(array.size() == 5, "TArray resize 扩大尺寸");
        CHECK(array[4] == 8 && array[0] == 5, "TArray resize 用 val 填充新元素");

        array.resize(1);
        CHECK(array.size() == 1, "TArray resize 缩小尺寸");
        CHECK(array.capacity() == 1, "TArray resize 大幅缩小时收缩容量");

        array.extend(3);
        CHECK(array.size() == 4, "TArray extend 增加尺寸");
        CHECK(array.capacity() >= 4, "TArray extend 保证容量");

        array.pop_back();
        CHECK(array.size() == 3, "TArray pop_back 减少尺寸");

        array.clear();
        CHECK(array.size() == 0 && array.capacity() == 0, "TArray clear 默认收缩");

        manifold::TArray<int> growing;
        for (int i = 0; i < 200; ++i)
            growing.push_back(i);
        CHECK(growing.size() == 200, "TArray push_back 尺寸正确");
        CHECK(growing.capacity() >= 200, "TArray push_back 自动扩容");
        CHECK(growing[0] == 0 && growing[199] == 199, "TArray push_back 元素顺序正确");

        growing.shrink_to_fit();
        CHECK(growing.capacity() == growing.size(), "TArray shrink_to_fit 容量等于尺寸");

        growing.clear(false);
        CHECK(growing.size() == 0 && growing.capacity() == 200, "TArray clear(false) 保留容量");
    }

    /// <summary>
    /// 校验 TArray 的元素访问与迭代器。
    /// </summary>
    void TestAccessAndIterators()
    {
        manifold::TArray<int> array(4);
        for (int i = 0; i < 4; ++i)
            array[i] = i * 10;

        CHECK(array.front() == 0 && array.back() == 30, "TArray front/back 正确");
        CHECK(array[2] == 20, "TArray operator[] 读取正确");
        CHECK(array.end() - array.begin() == 4, "TArray begin/end 迭代器差值等于尺寸");

        int sum = 0;
        for (int value : array)
            sum += value;
        CHECK(sum == 60, "TArray 范围 for 遍历正确");

        array.front() = -5;
        array.back()  = 55;
        CHECK(array[0] == -5 && array[3] == 55, "TArray 非常量 front/back 可写");

        const manifold::TArray<int>& constRef = array;
        CHECK(constRef[1] == 10 && constRef.front() == -5, "TArray const 访问正确");
        CHECK(constRef.end() - constRef.begin() == 4, "TArray const 迭代器差值正确");
    }

    /// <summary>
    /// 校验 TArray/TArrayView 的子视图与视图语义。
    /// </summary>
    void TestViews()
    {
        manifold::TArray<int> array(5);
        for (int i = 0; i < 5; ++i)
            array[i] = i + 1;

        manifold::TArrayView<int> view = array.view(1, 3);
        CHECK(view.size() == 3, "TArray::view 子视图尺寸正确");
        CHECK(view[0] == 2 && view[2] == 4, "TArray::view 子视图元素正确");
        CHECK(view.data() == &array[1], "TArray::view 指向原缓冲区");

        view[0] = 20;
        CHECK(array[1] == 20, "TArray::view 写入反映到原数组");

        const manifold::TArray<int>& constRef = array;
        manifold::TArrayView<const int> cview = constRef.view(2, 2);
        CHECK(cview.size() == 2 && cview[0] == 3 && cview[1] == 4, "TArray const view 正确");

        manifold::TArrayView<int> full = array.view();
        CHECK(full.size() == array.size() && full.data() == array.data(), "TArray view() 覆盖全部");

        manifold::TArrayView<int> converted = array;
        CHECK(converted.size() == 5 && converted[4] == 5, "TArray 隐式转换为 TArrayView");

        manifold::TArrayView<int> copyView(converted);
        CHECK(copyView.data() == converted.data() && copyView.size() == converted.size(),
              "TArrayView 拷贝构造");

        manifold::TArrayView<int> assignedView;
        assignedView = converted;
        CHECK(assignedView.data() == converted.data() && assignedView.size() == converted.size(),
              "TArrayView 拷贝赋值");
    }

    /// <summary>
    /// 校验 TArrayView 直接构造及空容器边界。
    /// </summary>
    void TestArrayViewAndEdges()
    {
        std::vector<int> source = {4, 5, 6, 7};
        manifold::TArrayView<const int> fromVector(source);
        CHECK(fromVector.size() == source.size(), "TArrayView(std::vector) 尺寸正确");
        CHECK(fromVector[0] == 4 && fromVector[3] == 7, "TArrayView(std::vector) 元素正确");
        CHECK(fromVector.begin() + 2 == fromVector.end() - 2, "TArrayView 迭代器运算正确");

        manifold::TArrayView<int> raw(source.data(), 2);
        CHECK(raw.size() == 2 && raw.front() == 4 && raw.back() == 5, "TArrayView(ptr,size) 正确");

        const std::vector<int> emptyVector;
        manifold::TArrayView<const int> emptyView(emptyVector);
        CHECK(emptyView.empty() && emptyView.size() == 0, "TArrayView 空 vector 尺寸为 0");

        manifold::TArrayView<int> defaultView;
        CHECK(defaultView.empty() && defaultView.data() == nullptr, "TArrayView 默认构造为空");

        manifold::TArray<int> emptyArray;
        CHECK(emptyArray.begin() == emptyArray.end(), "空 TArray begin == end");
    }
} // namespace

/// <summary>
/// 执行容器(TArray / TArrayView)全部单元测试。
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
