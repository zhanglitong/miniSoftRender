#pragma     once

#include    <cstddef>
#include    <limits>
#include    <type_traits>
#include    <vector>
#include    "optional_assert.h"
#include    "common.h"


namespace manifold 
{
    template <typename T>
    class   TArrayView 
    {
     public:
        using   Type    =   T;
        using   Iter    =   T *;
        using   IterC   =   const T *;

        TArrayView() : _ptr(nullptr), _size(0) 
        {}

        TArrayView(T *ptr, size_t size) 
            : _ptr(ptr)
            , _size(size) 
        {}
        TArrayView(const std::vector<std::remove_cv_t<T>> &v)
          : _ptr(v.empty() ? nullptr : &v[0])
          , _size(v.size()) 
        {}

        TArrayView(const TArrayView &other) 
        {
            _ptr    =   other._ptr;
            _size   =   other._size;
        }

        inline  TArrayView &operator=(const TArrayView &other)
        {
            _ptr    =   other._ptr;
            _size   =   other._size;
            return *this;
        }

        // allows conversion to a const TArrayView
        inline  operator TArrayView<const T>() const { return {_ptr, _size}; }

        inline  const T &operator[](size_t i) const 
        {
            return _ptr[i];
        }

        inline T &operator[](size_t i) 
        {
            return _ptr[i];
        }


        inline  const T &operator[](int i) const 
        {
            return _ptr[i];
        }

        inline T &operator[](int i) 
        {
            return _ptr[i];
        }

        inline  const T &operator[](uint32_t i) const 
        {
            return _ptr[i];
        }

        inline T &operator[](uint32_t i) 
        {
            return _ptr[i];
        }

        inline  IterC   cbegin() const { return _ptr; }
        inline  IterC   cend() const { return _ptr + _size; }

        inline  IterC   begin() const { return cbegin(); }
        inline  IterC   end() const { return cend(); }

        inline  Iter    begin() { return _ptr; }
        inline  Iter    end()   { return _ptr + _size; }

        inline  const T &front() const 
        {
            ASSERT(_size != 0,std::out_of_range("Attempt to take the front of an empty vector"));
            return _ptr[0];
        }

        inline  const T &back() const 
        {
            ASSERT(_size != 0,
                   std::out_of_range("Attempt to take the back of an empty vector"));
            return _ptr[_size - 1];
        }

        inline  T &front() 
        {
            ASSERT(_size != 0,std::out_of_range("Attempt to take the front of an empty vector"));
            return _ptr[0];
        }

        inline  T &back() 
        {
            ASSERT(_size != 0,std::out_of_range("Attempt to take the back of an empty vector"));
            return _ptr[_size - 1];
        }

        inline  size_t size() const { return _size; }

        inline  bool empty() const { return _size == 0; }

        inline  TArrayView<T> view(size_t offset = 0,size_t length = std::numeric_limits<size_t>::max())
        {
            if (length == std::numeric_limits<size_t>::max())
              length = this->_size - offset;
            ASSERT(length >= 0, std::out_of_range("Vec::view out of range"));
            ASSERT(offset + length <= this->_size && offset >= 0,std::out_of_range("Vec::view out of range"));
            return TArrayView<T>(this->_ptr + offset, length);
        }

        inline  TArrayView<const T> cview(size_t offset = 0,size_t length = std::numeric_limits<size_t>::max()) const 
        {
            if (length == std::numeric_limits<size_t>::max())
              length = this->_size - offset;
            ASSERT(length >= 0, std::out_of_range("Vec::cview out of range"));
            ASSERT(offset + length <= this->_size && offset >= 0,std::out_of_range("Vec::cview out of range"));
            return TArrayView<const T>(this->_ptr + offset, length);
        }

        inline  TArrayView<const T> view(size_t offset = 0,size_t length = std::numeric_limits<size_t>::max()) const 
        {
            return cview(offset, length);
        }
        inline  T*      data()          { return this->_ptr; }
        inline  const T*data() const    { return this->_ptr; }
    public:
        T*        _ptr    =   nullptr;
        size_t    _size   =   0;
    };


    using   ViewUint8      =   TArrayView<uint8_t>;
    using   ViewInt        =   TArrayView<int>;
    using   ViewUint       =   TArrayView<uint32_t>;
    using   ViewUint64     =   TArrayView<uint64_t>;
    using   ViewFloat      =   TArrayView<float>;
    using   ViewDouble     =   TArrayView<double>;


    using   ViewIVec2      =   TArrayView<ivec2>;
    using   ViewVec2       =   TArrayView<vec2>;
          
    using   ViewIVec3      =   TArrayView<ivec3>;
    using   ViewVec3       =   TArrayView<vec3>;
          
    using   ViewIVec4      =   TArrayView<ivec4>;
    using   ViewVec4       =   TArrayView<vec4>;

    using   CViewUint8      =   TArrayView<const uint8_t>;
    using   CViewInt        =   TArrayView<const int>;
    using   CViewUint       =   TArrayView<const uint32_t>;
    using   CViewUint64     =   TArrayView<const uint64_t>;
    using   CViewFloat      =   TArrayView<const float>;
    using   CViewDouble     =   TArrayView<const double>;

    using   CViewIVec2      =   TArrayView<const ivec2>;
    using   CViewVec2       =   TArrayView<const vec2>;

    using   CViewIVec3      =   TArrayView<const ivec3>;
    using   CViewVec3       =   TArrayView<const vec3>;

    using   CViewIVec4      =   TArrayView<const ivec4>;
    using   CViewVec4       =   TArrayView<const vec4>;

}
