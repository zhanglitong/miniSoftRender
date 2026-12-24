#pragma     once
#include    <cstddef>
#include    <limits>
#include    <type_traits>
#include    <vector>
#include    "FEOptionalAssert.h"
#include    "FECommon.h"

namespace   FE
{
    template<typename T>
    class FETArrayView
    {
    public:
        using Type  = T;
        using Iter  = T*;
        using IterC = const T*;

        FETArrayView()
            : _ptr(nullptr), _size(0)
        {
        }

        FETArrayView(T* ptr, size_t size)
            : _ptr(ptr), _size(size)
        {
        }
        FETArrayView(const std::vector<std::remove_cv_t<T>>& v)
            : _ptr(v.empty() ? nullptr : &v[0]), _size(v.size())
        {
        }

        FETArrayView(const FETArrayView& other)
        {
            _ptr  = other._ptr;
            _size = other._size;
        }

        inline FETArrayView& operator=(const FETArrayView& other)
        {
            _ptr  = other._ptr;
            _size = other._size;
            return *this;
        }

        // 允许转换为 const FETArrayView
        inline operator FETArrayView<const T>() const
        {
            return {_ptr, _size};
        }

        inline const T& operator[](size_t i) const
        {
            return _ptr[i];
        }

        inline T& operator[](size_t i)
        {
            return _ptr[i];
        }

        inline const T& operator[](int i) const
        {
            return _ptr[i];
        }

        inline T& operator[](int i)
        {
            return _ptr[i];
        }

        inline const T& operator[](uint32_t i) const
        {
            return _ptr[i];
        }

        inline T& operator[](uint32_t i)
        {
            return _ptr[i];
        }

#if defined(__linux__) && defined(__x86_64__)
        // Linux LP64: size_t 为 unsigned long，manifold Uint64 为 unsigned long long，
        // 是不同类型；缺少该重载会让 Uint64 索引在 size_t/int/uint32_t 间产生歧义
        inline const T& operator[](unsigned long long i) const
        {
            return _ptr[i];
        }

        inline T& operator[](unsigned long long i)
        {
            return _ptr[i];
        }
#endif

        inline IterC cbegin() const
        {
            return _ptr;
        }
        inline IterC cend() const
        {
            return _ptr + _size;
        }

        inline IterC begin() const
        {
            return cbegin();
        }
        inline IterC end() const
        {
            return cend();
        }

        inline Iter begin()
        {
            return _ptr;
        }
        inline Iter end()
        {
            return _ptr + _size;
        }

        inline const T& front() const
        {
            ASSERT(_size != 0, std::out_of_range("Attempt to take the front of an empty vector"));
            return _ptr[0];
        }

        inline const T& back() const
        {
            ASSERT(_size != 0,
                   std::out_of_range("Attempt to take the back of an empty vector"));
            return _ptr[_size - 1];
        }

        inline T& front()
        {
            ASSERT(_size != 0, std::out_of_range("Attempt to take the front of an empty vector"));
            return _ptr[0];
        }

        inline T& back()
        {
            ASSERT(_size != 0, std::out_of_range("Attempt to take the back of an empty vector"));
            return _ptr[_size - 1];
        }

        inline size_t size() const
        {
            return _size;
        }

        inline bool empty() const
        {
            return _size == 0;
        }

        inline FETArrayView<T> view(size_t offset = 0, size_t length = std::numeric_limits<size_t>::max())
        {
            if (length == std::numeric_limits<size_t>::max())
                length = this->_size - offset;
            ASSERT(length >= 0, std::out_of_range("Vec::view out of range"));
            ASSERT(offset + length <= this->_size && offset >= 0, std::out_of_range("Vec::view out of range"));
            return FETArrayView<T>(this->_ptr + offset, length);
        }

        inline FETArrayView<const T> cview(size_t offset = 0, size_t length = std::numeric_limits<size_t>::max()) const
        {
            if (length == std::numeric_limits<size_t>::max())
                length = this->_size - offset;
            ASSERT(length >= 0, std::out_of_range("Vec::cview out of range"));
            ASSERT(offset + length <= this->_size && offset >= 0, std::out_of_range("Vec::cview out of range"));
            return FETArrayView<const T>(this->_ptr + offset, length);
        }

        inline FETArrayView<const T> view(size_t offset = 0, size_t length = std::numeric_limits<size_t>::max()) const
        {
            return cview(offset, length);
        }
        inline T* data()
        {
            return this->_ptr;
        }
        inline const T* data() const
        {
            return this->_ptr;
        }

    public:
        T*     _ptr  = nullptr;
        size_t _size = 0;
    };

    using ViewUint8  = FETArrayView<uint8_t>;
    using ViewInt    = FETArrayView<int>;
    using ViewUint   = FETArrayView<uint32_t>;
    using ViewUint64 = FETArrayView<uint64_t>;
    using ViewFloat  = FETArrayView<float>;
    using ViewDouble = FETArrayView<double>;

    using ViewIVec2 = FETArrayView<ivec2>;
    using ViewVec2  = FETArrayView<vec2>;

    using ViewIVec3 = FETArrayView<ivec3>;
    using ViewVec3  = FETArrayView<vec3>;

    using ViewIVec4 = FETArrayView<ivec4>;
    using ViewVec4  = FETArrayView<vec4>;

    using CViewUint8  = FETArrayView<const uint8_t>;
    using CViewInt    = FETArrayView<const int>;
    using CViewUint   = FETArrayView<const uint32_t>;
    using CViewUint64 = FETArrayView<const uint64_t>;
    using CViewFloat  = FETArrayView<const float>;
    using CViewDouble = FETArrayView<const double>;

    using CViewIVec2 = FETArrayView<const ivec2>;
    using CViewVec2  = FETArrayView<const vec2>;

    using CViewIVec3 = FETArrayView<const ivec3>;
    using CViewVec3  = FETArrayView<const vec3>;

    using CViewIVec4 = FETArrayView<const ivec4>;
    using CViewVec4  = FETArrayView<const vec4>;

}
