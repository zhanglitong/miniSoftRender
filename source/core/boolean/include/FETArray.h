

#pragma once

#include    <vector>
#include    <assert.h>
#include    "FETArrayView.h"

namespace   FE
{
    template<typename T>
    class FETArray : public FETArrayView<T>
    {
    public:
        FETArray()
        {
        }

        FETArray(size_t size)
        {
            reserve(size);
            FETArrayView<T>::_size = size;
        }

        FETArray(size_t size, T val)
        {
            resize(size, val);
        }

        FETArray(const FETArray<T>& vec)
        {
            *this = FETArray(vec.view());
        }

        FETArray(const FETArrayView<const T>& vec)
        {
            FETArrayView<T>::_size = vec.size();
            _capacity            = FETArrayView<T>::_size;
            auto policy          = autoPolicy(FETArrayView<T>::_size);
            if (FETArrayView<T>::_size != 0)
            {
                FETArrayView<T>::_ptr = reinterpret_cast<T*>(malloc(FETArrayView<T>::_size * sizeof(T)));
                ASSERT(FETArrayView<T>::_ptr != nullptr, std::bad_alloc());
                TracyAllocS(FETArrayView<T>::_ptr, FETArrayView<T>::_size * sizeof(T), 3);
                copy(policy, vec.begin(), vec.end(), FETArrayView<T>::_ptr);
            }
        }

        FETArray(const std::vector<T>& vec)
        {
            FETArrayView<T>::_size = vec.size();
            _capacity            = FETArrayView<T>::_size;
            auto policy          = autoPolicy(FETArrayView<T>::_size);
            if (FETArrayView<T>::_size != 0)
            {
                FETArrayView<T>::_ptr = reinterpret_cast<T*>(malloc(FETArrayView<T>::_size * sizeof(T)));
                assert(FETArrayView<T>::_ptr != nullptr);
                TracyAllocS(FETArrayView<T>::_ptr, FETArrayView<T>::_size * sizeof(T), 3);
                copy(policy, vec.begin(), vec.end(), FETArrayView<T>::_ptr);
            }
        }

        FETArray(FETArray<T>&& vec)
        {
            FETArrayView<T>::_ptr      = vec.FETArrayView<T>::_ptr;
            FETArrayView<T>::_size     = vec.FETArrayView<T>::_size;
            _capacity                = vec._capacity;
            vec.FETArrayView<T>::_ptr  = nullptr;
            vec.FETArrayView<T>::_size = 0;
            vec._capacity            = 0;
        }

        operator FETArrayView<T>()
        {
            return {FETArrayView<T>::_ptr, FETArrayView<T>::_size};
        }
        operator FETArrayView<const T>() const
        {
            return {FETArrayView<T>::_ptr, FETArrayView<T>::_size};
        }

        ~FETArray()
        {
            if (FETArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(FETArrayView<T>::_ptr, 3);
                free(FETArrayView<T>::_ptr);
            }
            FETArrayView<T>::_ptr  = nullptr;
            FETArrayView<T>::_size = 0;
            _capacity            = 0;
        }

        FETArray<T>& operator=(const FETArray<T>& other)
        {
            if (&other == this)
                return *this;
            if (FETArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(FETArrayView<T>::_ptr, 3);
                free(FETArrayView<T>::_ptr);
            }
            FETArrayView<T>::_size = other.FETArrayView<T>::_size;
            _capacity            = other.FETArrayView<T>::_size;
            if (FETArrayView<T>::_size != 0)
            {
                FETArrayView<T>::_ptr = reinterpret_cast<T*>(malloc(FETArrayView<T>::_size * sizeof(T)));
                ASSERT(FETArrayView<T>::_ptr != nullptr, std::bad_alloc());
                TracyAllocS(FETArrayView<T>::_ptr, FETArrayView<T>::_size * sizeof(T), 3);
                FE::copy(other.begin(), other.end(), FETArrayView<T>::_ptr);
            }
            return *this;
        }

        FETArray<T>& operator=(FETArray<T>&& other)
        {
            if (&other == this)
                return *this;
            if (FETArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(FETArrayView<T>::_ptr, 3);
                free(FETArrayView<T>::_ptr);
            }
            FETArrayView<T>::_size       = other.FETArrayView<T>::_size;
            _capacity                  = other._capacity;
            FETArrayView<T>::_ptr        = other.FETArrayView<T>::_ptr;
            other.FETArrayView<T>::_ptr  = nullptr;
            other.FETArrayView<T>::_size = 0;
            other._capacity            = 0;
            return *this;
        }

        operator FETArrayView<T>() const
        {
            return {FETArrayView<T>::_ptr, FETArrayView<T>::_size};
        }

        void swap(FETArray<T>& other)
        {
            std::swap(FETArrayView<T>::_ptr, other.FETArrayView<T>::_ptr);
            std::swap(FETArrayView<T>::_size, other.FETArrayView<T>::_size);
            std::swap(_capacity, other._capacity);
        }

        inline void push_back(const T& val, bool seq = false)
        {
            if (FETArrayView<T>::_size >= _capacity)
            {
                // 避免当 val 是本数组元素的引用时产生悬垂指针
                T val_copy = val;
                reserve(_capacity == 0 ? 128 : _capacity * 2, seq);
                FETArrayView<T>::_ptr[FETArrayView<T>::_size++] = val_copy;
                return;
            }
            FETArrayView<T>::_ptr[FETArrayView<T>::_size++] = val;
        }

        inline void extend(size_t n, bool seq = false)
        {
            if (FETArrayView<T>::_size + n >= _capacity)
                reserve(_capacity == 0 ? 128 : std::max(_capacity * 2, FETArrayView<T>::_size + n), seq);
            FETArrayView<T>::_size += n;
        }

        void reserve(size_t n, bool seq = false)
        {
            if (n > _capacity)
            {
                T* newBuffer = reinterpret_cast<T*>(malloc(n * sizeof(T)));
                assert(newBuffer != nullptr);
                TracyAllocS(newBuffer, n * sizeof(T), 3);
                if (FETArrayView<T>::_size > 0)
                    FE::copy(seq ? ExecutionPolicy::Seq : autoPolicy(FETArrayView<T>::_size), FETArrayView<T>::_ptr, FETArrayView<T>::_ptr + FETArrayView<T>::_size, newBuffer);
                if (FETArrayView<T>::_ptr != nullptr)
                {
                    TracyFreeS(FETArrayView<T>::_ptr, 3);
                    free(FETArrayView<T>::_ptr);
                }
                FETArrayView<T>::_ptr = newBuffer;
                _capacity           = n;
            }
        }

        void resize(size_t newSize, T val = T())
        {
            bool shrink = FETArrayView<T>::_size > 2 * newSize;
            reserve(newSize);
            if (FETArrayView<T>::_size < newSize)
            {
                fill(autoPolicy(newSize - FETArrayView<T>::_size), FETArrayView<T>::_ptr + FETArrayView<T>::_size,
                     FETArrayView<T>::_ptr + newSize, val);
            }
            FETArrayView<T>::_size = newSize;
            if (shrink)
                shrink_to_fit();
        }

        void pop_back()
        {
            resize(FETArrayView<T>::_size - 1);
        }

        void clear(bool shrink = true)
        {
            FETArrayView<T>::_size = 0;
            if (shrink)
                shrink_to_fit();
        }

        void shrink_to_fit()
        {
            T* newBuffer = nullptr;
            if (FETArrayView<T>::_size > 0)
            {
                newBuffer = reinterpret_cast<T*>(malloc(FETArrayView<T>::_size * sizeof(T)));
                TracyAllocS(newBuffer, FETArrayView<T>::_size * sizeof(T), 3);
                FE::copy(FETArrayView<T>::_ptr, FETArrayView<T>::_ptr + FETArrayView<T>::_size, newBuffer);
            }
            if (FETArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(FETArrayView<T>::_ptr, 3);
                free(FETArrayView<T>::_ptr);
            }
            FETArrayView<T>::_ptr = newBuffer;
            _capacity           = FETArrayView<T>::_size;
        }

        size_t capacity() const
        {
            return _capacity;
        }

    private:
        size_t _capacity = 0;
        static_assert(std::is_trivially_destructible<T>::value);
    };

    using ArrayUint8  = FETArray<uint8_t>;
    using ArrayInt    = FETArray<int>;
    using ArrayUint   = FETArray<uint32_t>;
    using ArrayUint64 = FETArray<uint64_t>;
    using ArrayFloat  = FETArray<float>;
    using ArrayDouble = FETArray<double>;

    using ArrayIVec2 = FETArray<ivec2>;
    using ArrayVec2  = FETArray<vec2>;

    using ArrayIVec3 = FETArray<ivec3>;
    using ArrayVec3  = FETArray<vec3>;

    using ArrayIVec4 = FETArray<ivec4>;
    using ArrayVec4  = FETArray<vec4>;
}
