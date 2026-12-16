#pragma     once
#include    "./FEParallel.h"
#include    "./FEUtils.h"
#include    "../include/FETArray.h"
#include    "../include/FECommon.h"
#include    "../include/FEOptionalAssert.h"

namespace   FE
{
    /// <summary>
    /// 判断向量的第一个分量是否为有限值
    /// </summary>
    /// <typeparam name="T">支持下标访问的向量类型</typeparam>
    /// <param name="v">待检查的值</param>
    /// <returns>第一个分量有限返回 true</returns>
    template<typename T>
    inline bool firstFinite(T v)
    {
        return std::isfinite(v[0]);
    }

    /// <summary>
    /// double 特化:判断标量是否为有限值
    /// </summary>
    /// <param name="v">待检查的值</param>
    /// <returns>有限返回 true</returns>
    template<>
    inline bool firstFinite<double>(double v)
    {
        return std::isfinite(v);
    }

    class FESparseIndices
    {
        /// <summary>
        /// 稀疏索引对集合:{p1: q1, p2: q2, ...} 按 p1 q1 p2 q2 或 q1 p1 q2 p2
        /// 的布局存储(取决于字节序),从而按 (p &lt;&lt; 32) | q 排序
        /// </summary>
    public:
#if defined(__BYTE_ORDER) && __BYTE_ORDER == __BIG_ENDIAN ||                 \
    defined(__BIG_ENDIAN__) || defined(__ARMEB__) || defined(__THUMBEB__) || \
    defined(__AARCH64EB__) || defined(_MIBSEB) || defined(__MIBSEB) ||       \
    defined(__MIBSEB__)
        static constexpr size_t pOffset = 0;
#elif defined(__BYTE_ORDER) && __BYTE_ORDER == __LITTLE_ENDIAN ||          \
    defined(__LITTLE_ENDIAN__) || defined(__ARMEL__) ||                    \
    defined(__THUMBEL__) || defined(__AARCH64EL__) || defined(_MIPSEL) ||  \
    defined(__MIPSEL) || defined(__MIPSEL__) || defined(__EMSCRIPTEN__) || \
    defined(_WIN32)
        static constexpr size_t pOffset = 1;
#else
#error "unknown architecture"
#endif
        /// <summary>
        /// 将两个 32 位索引编码为一个 64 位值 (p &lt;&lt; 32) | q
        /// </summary>
        /// <param name="p">第一个索引</param>
        /// <param name="q">第二个索引</param>
        /// <returns>编码后的 64 位值</returns>
        static constexpr int64_t EncodePQ(int p, int q)
        {
            return (int64_t(p) << 32) | q;
        }

        /// <summary>
        /// 构造空集合
        /// </summary>
        FESparseIndices() = default;
        /// <summary>
        /// 构造可容纳指定数量索引对的集合
        /// </summary>
        /// <param name="size">索引对数量</param>
        FESparseIndices(size_t size)
        {
            data_ = FETArray<char>(size * sizeof(int64_t));
        }

        /// <summary>
        /// 清空所有索引对
        /// </summary>
        void clear()
        {
            data_.clear(false);
        }

        /// <summary>
        /// 将多个 FESparseIndices 的内容拼接合并到当前集合
        /// </summary>
        /// <param name="indices">待合并的索引集合列表</param>
        void fromIndices(const std::vector<FESparseIndices>& indices)
        {
            std::vector<size_t> sizes;
            size_t              total_size = 0;
            for (const auto& ind : indices)
            {
                sizes.push_back(total_size);
                total_size += ind.data_.size();
            }
            data_ = FETArray<char>(total_size);
            for_each_n(ExecutionPolicy::Par, countAt(0), indices.size(), [&](size_t i)
                       { std::copy(indices[i].data_.begin(), indices[i].data_.end(), data_.begin() + sizes[i]); });
        }

        /// <summary>
        /// 索引对数量
        /// </summary>
        /// <returns>索引对个数</returns>
        size_t size() const
        {
            return data_.size() / sizeof(int64_t);
        }

        /// <summary>
        /// 提取所有索引对的 p 或 q 分量,组成整型数组
        /// </summary>
        /// <param name="use_q">为 true 提取 q 分量,否则提取 p 分量</param>
        /// <returns>提取出的索引数组</returns>
        FETArray<int> copy(bool use_q) const
        {
            FETArray<int> out(size());
            size_t      offset = pOffset;
            if (use_q)
                offset = 1 - offset;
            const int* p = ptr();
            for_each(autoPolicy(out.size()), countAt(0_uz), countAt(out.size()), [&](size_t i)
                     { out[i] = p[i * 2 + offset]; });
            return out;
        }

        /// <summary>
        /// 按编码后的 64 位值排序所有索引对
        /// </summary>
        void sort()
        {
            FETArrayView<int64_t> view = asVec64();
            stable_sort(view.begin(), view.end());
        }

        /// <summary>
        /// 调整索引对数量,新增位置填充 -1
        /// </summary>
        /// <param name="size">新的索引对数量</param>
        void resize(size_t size)
        {
            data_.resize(size * sizeof(int64_t), -1);
        }

        /// <summary>
        /// 获取指定索引对中 p 或 q 分量的引用
        /// </summary>
        /// <param name="i">索引对下标</param>
        /// <param name="use_q">为 true 访问 q 分量,否则访问 p 分量</param>
        /// <returns>分量引用</returns>
        inline int& get(size_t i, bool use_q)
        {
            if (use_q)
                return ptr()[2 * i + 1 - pOffset];
            else
                return ptr()[2 * i + pOffset];
        }

        /// <summary>
        /// 获取指定索引对中 p 或 q 分量的值
        /// </summary>
        /// <param name="i">索引对下标</param>
        /// <param name="use_q">为 true 访问 q 分量,否则访问 p 分量</param>
        /// <returns>分量值</returns>
        inline int get(size_t i, bool use_q) const
        {
            if (use_q)
                return ptr()[2 * i + 1 - pOffset];
            else
                return ptr()[2 * i + pOffset];
        }

        /// <summary>
        /// 获取指定索引对编码后的 64 位值
        /// </summary>
        /// <param name="i">索引对下标</param>
        /// <returns>编码值 (p &lt;&lt; 32) | q</returns>
        inline int64_t getPQ(size_t i) const
        {
            FETArrayView<const int64_t> view = asVec64();
            return view[i];
        }

        /// <summary>
        /// 设置指定索引对的 p、q 分量
        /// </summary>
        /// <param name="i">索引对下标</param>
        /// <param name="p">第一个索引</param>
        /// <param name="q">第二个索引</param>
        inline void set(size_t i, int p, int q)
        {
            FETArrayView<int64_t> view = asVec64();
            view[i]                  = EncodePQ(p, q);
        }

        /// <summary>
        /// 用编码后的 64 位值设置指定索引对
        /// </summary>
        /// <param name="i">索引对下标</param>
        /// <param name="pq">编码值 (p &lt;&lt; 32) | q</param>
        inline void setPQ(size_t i, int64_t pq)
        {
            FETArrayView<int64_t> view = asVec64();
            view[i]                  = pq;
        }

        /// <summary>
        /// 将底层数据视为 64 位整型视图
        /// </summary>
        /// <returns>可写的 64 位视图</returns>
        FETArrayView<int64_t> asVec64()
        {
            return FETArrayView<int64_t>(reinterpret_cast<int64_t*>(data_.data()), data_.size() / sizeof(int64_t));
        }

        /// <summary>
        /// 将底层数据视为只读的 64 位整型视图
        /// </summary>
        /// <returns>只读的 64 位视图</returns>
        FETArrayView<const int64_t> asVec64() const
        {
            return FETArrayView<const int64_t>(
                reinterpret_cast<const int64_t*>(data_.data()),
                data_.size() / sizeof(int64_t));
        }

        /// <summary>
        /// 将底层数据视为 32 位整型视图
        /// </summary>
        /// <returns>可写的 32 位视图</returns>
        FETArrayView<int32_t> asVec32()
        {
            return FETArrayView<int32_t>(reinterpret_cast<int32_t*>(data_.data()), data_.size() / sizeof(int32_t));
        }

        /// <summary>
        /// 将底层数据视为只读的 32 位整型视图
        /// </summary>
        /// <returns>只读的 32 位视图</returns>
        FETArrayView<const int32_t> asVec32() const
        {
            return FETArrayView<const int32_t>(
                reinterpret_cast<const int32_t*>(data_.data()), data_.size() / sizeof(int32_t));
        }

        /// <summary>
        /// 追加一个索引对 (p, q)
        /// </summary>
        /// <param name="p">第一个索引</param>
        /// <param name="q">第二个索引</param>
        /// <param name="seq">是否以串行方式扩展存储</param>
        inline void add(int p, int q, bool seq = false)
        {
            data_.extend(sizeof(int64_t), seq);
            set(size() - 1, p, q);
        }

        /// <summary>
        /// 排序并去除重复的索引对
        /// </summary>
        void uniques()
        {
            sort();
            FETArrayView<int64_t> view    = asVec64();
            size_t              newSize = unique(view.begin(), view.end()) - view.begin();
            resize(newSize);
        }

        /// <summary>
        /// 删除与标记数组 S 中值为 0 的条目对应的索引对
        /// </summary>
        /// <param name="S">与索引对一一对应的标记数组,会被同步重排</param>
        /// <returns>剩余索引对数量</returns>
        size_t removeZeros(FETArray<int>& S)
        {
            DEBUG_ASSERT(S.size() == size(), userErr, "Different number of values than indicies!");

            FETArray<size_t> new2Old(S.size());
            sequence(new2Old.begin(), new2Old.end());

            size_t size = copy_if(
                              countAt(0_uz), countAt(S.size()), new2Old.begin(), [&S](const size_t i)
                              { return S[i] != 0; }) -
                          new2Old.begin();

            new2Old.resize(size);

            permute(S, new2Old);
            FETArray<char> tmp(std::move(data_));
            resize(size);
            gather(new2Old.begin(), new2Old.end(),
                   reinterpret_cast<int64_t*>(tmp.data()),
                   reinterpret_cast<int64_t*>(data_.data()));

            return size;
        }

        /// <summary>
        /// 保留向量 v 中第一个分量为有限值的条目,并同步筛选索引对
        /// </summary>
        /// <typeparam name="T">向量元素类型</typeparam>
        /// <param name="v">待筛选的向量数组</param>
        /// <param name="x">与索引对对应的整型数组,会被同步重排</param>
        /// <returns>保留的条目数量</returns>
        template<typename T>
        size_t KeepFinite(FETArray<T>& v, FETArray<int>& x)
        {
            DEBUG_ASSERT(x.size() == size(), userErr, "Different number of values than indicies!");

            FETArray<int> new2Old(v.size());
            size_t      size = copy_if(countAt(0_uz), countAt(v.size()), new2Old.begin(), [&v](size_t i)
                                       { return firstFinite(v[i]); }) -
                          new2Old.begin();

            new2Old.resize(size);

            permute(v, new2Old);
            permute(x, new2Old);
            FETArray<char> tmp(std::move(data_));
            resize(size);
            gather(new2Old.begin(), new2Old.end(),
                   reinterpret_cast<int64_t*>(tmp.data()),
                   reinterpret_cast<int64_t*>(data_.data()));

            return size;
        }

    private:
        FETArray<char> data_;
        /// <summary>
        /// 获取底层数据的整型指针
        /// </summary>
        /// <returns>可写指针</returns>
        inline int* ptr()
        {
            return reinterpret_cast<int32_t*>(data_.data());
        }
        /// <summary>
        /// 获取底层数据的只读整型指针
        /// </summary>
        /// <returns>只读指针</returns>
        inline const int* ptr() const
        {
            return reinterpret_cast<const int32_t*>(data_.data());
        }
    };

}
