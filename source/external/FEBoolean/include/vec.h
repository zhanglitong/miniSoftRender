

#pragma once

#include    <vector>
#include    <assert.h>
#include    "vec_view.h"

namespace   manifold
{
    template<typename T>
    class TArray : public TArrayView<T>
    {
    public:
        TArray()
        {
        }

        TArray(size_t size)
        {
            reserve(size);
            TArrayView<T>::_size = size;
        }

        TArray(size_t size, T val)
        {
            resize(size, val);
        }

        TArray(const TArray<T>& vec)
        {
            *this = TArray(vec.view());
        }

        TArray(const TArrayView<const T>& vec)
        {
            TArrayView<T>::_size = vec.size();
            _capacity            = TArrayView<T>::_size;
            auto policy          = autoPolicy(TArrayView<T>::_size);
            if (TArrayView<T>::_size != 0)
            {
                TArrayView<T>::_ptr = reinterpret_cast<T*>(malloc(TArrayView<T>::_size * sizeof(T)));
                ASSERT(TArrayView<T>::_ptr != nullptr, std::bad_alloc());
                TracyAllocS(TArrayView<T>::_ptr, TArrayView<T>::_size * sizeof(T), 3);
                copy(policy, vec.begin(), vec.end(), TArrayView<T>::_ptr);
            }
        }

        TArray(const std::vector<T>& vec)
        {
            TArrayView<T>::_size = vec.size();
            _capacity            = TArrayView<T>::_size;
            auto policy          = autoPolicy(TArrayView<T>::_size);
            if (TArrayView<T>::_size != 0)
            {
                TArrayView<T>::_ptr = reinterpret_cast<T*>(malloc(TArrayView<T>::_size * sizeof(T)));
                assert(TArrayView<T>::_ptr != nullptr);
                TracyAllocS(TArrayView<T>::_ptr, TArrayView<T>::_size * sizeof(T), 3);
                copy(policy, vec.begin(), vec.end(), TArrayView<T>::_ptr);
            }
        }

        TArray(TArray<T>&& vec)
        {
            TArrayView<T>::_ptr      = vec.TArrayView<T>::_ptr;
            TArrayView<T>::_size     = vec.TArrayView<T>::_size;
            _capacity                = vec._capacity;
            vec.TArrayView<T>::_ptr  = nullptr;
            vec.TArrayView<T>::_size = 0;
            vec._capacity            = 0;
        }

        operator TArrayView<T>()
        {
            return {TArrayView<T>::_ptr, TArrayView<T>::_size};
        }
        operator TArrayView<const T>() const
        {
            return {TArrayView<T>::_ptr, TArrayView<T>::_size};
        }

        ~TArray()
        {
            if (TArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(TArrayView<T>::_ptr, 3);
                free(TArrayView<T>::_ptr);
            }
            TArrayView<T>::_ptr  = nullptr;
            TArrayView<T>::_size = 0;
            _capacity            = 0;
        }

        TArray<T>& operator=(const TArray<T>& other)
        {
            if (&other == this)
                return *this;
            if (TArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(TArrayView<T>::_ptr, 3);
                free(TArrayView<T>::_ptr);
            }
            TArrayView<T>::_size = other.TArrayView<T>::_size;
            _capacity            = other.TArrayView<T>::_size;
            if (TArrayView<T>::_size != 0)
            {
                TArrayView<T>::_ptr = reinterpret_cast<T*>(malloc(TArrayView<T>::_size * sizeof(T)));
                ASSERT(TArrayView<T>::_ptr != nullptr, std::bad_alloc());
                TracyAllocS(TArrayView<T>::_ptr, TArrayView<T>::_size * sizeof(T), 3);
                manifold::copy(other.begin(), other.end(), TArrayView<T>::_ptr);
            }
            return *this;
        }

        TArray<T>& operator=(TArray<T>&& other)
        {
            if (&other == this)
                return *this;
            if (TArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(TArrayView<T>::_ptr, 3);
                free(TArrayView<T>::_ptr);
            }
            TArrayView<T>::_size       = other.TArrayView<T>::_size;
            _capacity                  = other._capacity;
            TArrayView<T>::_ptr        = other.TArrayView<T>::_ptr;
            other.TArrayView<T>::_ptr  = nullptr;
            other.TArrayView<T>::_size = 0;
            other._capacity            = 0;
            return *this;
        }

        operator TArrayView<T>() const
        {
            return {TArrayView<T>::_ptr, TArrayView<T>::_size};
        }

        void swap(TArray<T>& other)
        {
            std::swap(TArrayView<T>::_ptr, other.TArrayView<T>::_ptr);
            std::swap(TArrayView<T>::_size, other.TArrayView<T>::_size);
            std::swap(_capacity, other._capacity);
        }

        inline void push_back(const T& val, bool seq = false)
        {
            if (TArrayView<T>::_size >= _capacity)
            {
                // 避免当 val 是本数组元素的引用时产生悬垂指针
                T val_copy = val;
                reserve(_capacity == 0 ? 128 : _capacity * 2, seq);
                TArrayView<T>::_ptr[TArrayView<T>::_size++] = val_copy;
                return;
            }
            TArrayView<T>::_ptr[TArrayView<T>::_size++] = val;
        }

        inline void extend(size_t n, bool seq = false)
        {
            if (TArrayView<T>::_size + n >= _capacity)
                reserve(_capacity == 0 ? 128 : std::max(_capacity * 2, TArrayView<T>::_size + n), seq);
            TArrayView<T>::_size += n;
        }

        void reserve(size_t n, bool seq = false)
        {
            if (n > _capacity)
            {
                T* newBuffer = reinterpret_cast<T*>(malloc(n * sizeof(T)));
                assert(newBuffer != nullptr);
                TracyAllocS(newBuffer, n * sizeof(T), 3);
                if (TArrayView<T>::_size > 0)
                    manifold::copy(seq ? ExecutionPolicy::Seq : autoPolicy(TArrayView<T>::_size), TArrayView<T>::_ptr, TArrayView<T>::_ptr + TArrayView<T>::_size, newBuffer);
                if (TArrayView<T>::_ptr != nullptr)
                {
                    TracyFreeS(TArrayView<T>::_ptr, 3);
                    free(TArrayView<T>::_ptr);
                }
                TArrayView<T>::_ptr = newBuffer;
                _capacity           = n;
            }
        }

        void resize(size_t newSize, T val = T())
        {
            bool shrink = TArrayView<T>::_size > 2 * newSize;
            reserve(newSize);
            if (TArrayView<T>::_size < newSize)
            {
                fill(autoPolicy(newSize - TArrayView<T>::_size), TArrayView<T>::_ptr + TArrayView<T>::_size,
                     TArrayView<T>::_ptr + newSize, val);
            }
            TArrayView<T>::_size = newSize;
            if (shrink)
                shrink_to_fit();
        }

        void pop_back()
        {
            resize(TArrayView<T>::_size - 1);
        }

        void clear(bool shrink = true)
        {
            TArrayView<T>::_size = 0;
            if (shrink)
                shrink_to_fit();
        }

        void shrink_to_fit()
        {
            T* newBuffer = nullptr;
            if (TArrayView<T>::_size > 0)
            {
                newBuffer = reinterpret_cast<T*>(malloc(TArrayView<T>::_size * sizeof(T)));
                TracyAllocS(newBuffer, TArrayView<T>::_size * sizeof(T), 3);
                manifold::copy(TArrayView<T>::_ptr, TArrayView<T>::_ptr + TArrayView<T>::_size, newBuffer);
            }
            if (TArrayView<T>::_ptr != nullptr)
            {
                TracyFreeS(TArrayView<T>::_ptr, 3);
                free(TArrayView<T>::_ptr);
            }
            TArrayView<T>::_ptr = newBuffer;
            _capacity           = TArrayView<T>::_size;
        }

        size_t capacity() const
        {
            return _capacity;
        }

    private:
        size_t _capacity = 0;
        static_assert(std::is_trivially_destructible<T>::value);
    };

    using ArrayUint8  = TArray<uint8_t>;
    using ArrayInt    = TArray<int>;
    using ArrayUint   = TArray<uint32_t>;
    using ArrayUint64 = TArray<uint64_t>;
    using ArrayFloat  = TArray<float>;
    using ArrayDouble = TArray<double>;

    using ArrayIVec2 = TArray<ivec2>;
    using ArrayVec2  = TArray<vec2>;

    using ArrayIVec3 = TArray<ivec3>;
    using ArrayVec3  = TArray<vec3>;

    using ArrayIVec4 = TArray<ivec4>;
    using ArrayVec4  = TArray<vec4>;
}
