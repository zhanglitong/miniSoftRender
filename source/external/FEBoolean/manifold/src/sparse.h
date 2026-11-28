#pragma     once
#include    "./parallel.h"
#include    "./utils.h"
#include    "manifold/vec.h"
#include    "manifold/common.h"
#include    "manifold/optional_assert.h"

namespace manifold 
{
    template <typename T>
    inline bool firstFinite(T v) 
    {
        return std::isfinite(v[0]);
    }

    template <>
    inline bool firstFinite<double>(double v) 
    {
        return std::isfinite(v);
    }

    class   SparseIndices 
    {
    /// <summary>
    /// sparse indices where {p1: q1, p2: q2, ...} are laid out as
    /// p1 q1 p2 q2 or q1 p1 q2 p2, depending on endianness
    /// such that the indices are sorted by (p << 32) | q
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
        static constexpr int64_t EncodePQ(int p, int q) 
        {
            return (int64_t(p) << 32) | q;
        }

        SparseIndices() = default;
        SparseIndices(size_t size) { data_ = TArray<char>(size * sizeof(int64_t)); }

        void    clear() { data_.clear(false); }

        void    fromIndices(const std::vector<SparseIndices>& indices) 
        {
            std::vector<size_t> sizes;
            size_t total_size = 0;
            for (const auto& ind : indices) 
            {
                sizes.push_back(total_size);
                total_size += ind.data_.size();
            }
            data_ = TArray<char>(total_size);
            for_each_n(ExecutionPolicy::Par, countAt(0), indices.size(), [&](size_t i) 
            {
                std::copy(indices[i].data_.begin(), indices[i].data_.end(),data_.begin() + sizes[i]);
            });
        }

        size_t          size() const { return data_.size() / sizeof(int64_t); }

        TArray<int>     copy(bool use_q) const 
        {
            TArray<int> out(size());
            size_t offset = pOffset;
            if (use_q) 
                offset = 1 - offset;
            const int* p = ptr();
            for_each(autoPolicy(out.size()), countAt(0_uz), countAt(out.size()),[&](size_t i) { out[i] = p[i * 2 + offset]; });
            return out;
        }

        void    sort() 
        {
            TArrayView<int64_t> view = asVec64();
            stable_sort(view.begin(), view.end());
        }

        void    resize(size_t size) { data_.resize(size * sizeof(int64_t), -1); }

        inline int& get(size_t i, bool use_q) 
        {
            if (use_q)
                return ptr()[2 * i + 1 - pOffset];
            else
                return ptr()[2 * i + pOffset];
        }

        inline int get(size_t i, bool use_q) const 
        {
            if (use_q)
                return ptr()[2 * i + 1 - pOffset];
            else
                return ptr()[2 * i + pOffset];
        }

        inline int64_t getPQ(size_t i) const 
        {
            TArrayView<const int64_t> view = asVec64();
            return view[i];
        }

        inline void set(size_t i, int p, int q) 
        {
            TArrayView<int64_t> view = asVec64();
            view[i] = EncodePQ(p, q);
        }

        inline void setPQ(size_t i, int64_t pq) 
        {
            TArrayView<int64_t> view = asVec64();
            view[i] = pq;
        }

        TArrayView<int64_t> asVec64() 
        {
            return TArrayView<int64_t>(reinterpret_cast<int64_t*>(data_.data()),data_.size() / sizeof(int64_t));
        }

        TArrayView<const int64_t> asVec64() const 
        {
            return TArrayView<const int64_t>(
            reinterpret_cast<const int64_t*>(data_.data()),
            data_.size() / sizeof(int64_t));
        }

        TArrayView<int32_t> asVec32() 
        {
            return TArrayView<int32_t>(reinterpret_cast<int32_t*>(data_.data()),data_.size() / sizeof(int32_t));
        }

        TArrayView<const int32_t> asVec32() const 
        {
            return TArrayView<const int32_t>(
            reinterpret_cast<const int32_t*>(data_.data()),data_.size() / sizeof(int32_t));
        }

        inline void add(int p, int q, bool seq = false) 
        {
            data_.extend(sizeof(int64_t), seq);
            set(size() - 1, p, q);
        }

        void uniques() 
        {
            sort();
            TArrayView<int64_t> view = asVec64();
            size_t newSize = unique(view.begin(), view.end()) - view.begin();
            resize(newSize);
        }

        size_t removeZeros(TArray<int>& S) 
        {
            DEBUG_ASSERT(S.size() == size(), userErr,"Different number of values than indicies!");

            TArray<size_t> new2Old(S.size());
            sequence(new2Old.begin(), new2Old.end());

            size_t size = copy_if(
                                  countAt(0_uz)
                                , countAt(S.size())
                                , new2Old.begin()
                                , [&S](const size_t i) { return S[i] != 0; }) - new2Old.begin();

            new2Old.resize(size);

            permute(S, new2Old);
            TArray<char> tmp(std::move(data_));
            resize(size);
            gather(new2Old.begin(), new2Old.end(),
                reinterpret_cast<int64_t*>(tmp.data()),
                reinterpret_cast<int64_t*>(data_.data()));

            return size;
        }

        template <typename T>
        size_t KeepFinite(TArray<T>& v, TArray<int>& x) 
        {
            DEBUG_ASSERT(x.size() == size(), userErr,"Different number of values than indicies!");

            TArray<int> new2Old(v.size());
            size_t size = copy_if(countAt(0_uz)
                                , countAt(v.size())
                                , new2Old.begin()
                                ,[&v](size_t i) { return firstFinite(v[i]); }) - new2Old.begin();

            new2Old.resize(size);

            permute(v, new2Old);
            permute(x, new2Old);
            TArray<char> tmp(std::move(data_));
            resize(size);
            gather(new2Old.begin(), new2Old.end(),
                    reinterpret_cast<int64_t*>(tmp.data()),
                    reinterpret_cast<int64_t*>(data_.data()));

            return size;
        }

     private:
        TArray<char> data_;
        inline int*       ptr() { return reinterpret_cast<int32_t*>(data_.data()); }
        inline const int* ptr() const 
        {
            return reinterpret_cast<const int32_t*>(data_.data());
        }
    };

}
