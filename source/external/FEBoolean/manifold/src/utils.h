#pragma     once
#include    <atomic>
#include    <memory>
#include    <mutex>
#include    <unordered_map>
#include    <iterator>
#include    <type_traits>
#include    "manifold/vec.h"
#include    "manifold/common.h"
#include    "manifold/optional_assert.h"


namespace manifold 
{
    template <typename T, typename T1>
    inline  void permute(TArray<T>& inOut, const TArray<T1>& new2Old) 
    {
        TArray<T> tmp(std::move(inOut));
        inOut.resize(new2Old.size());
        gather(new2Old.begin(), new2Old.end(), tmp.begin(), inOut.begin());
    }

    template <typename T, typename T1>
    inline  void    permute(std::vector<T>& inOut, const TArray<T1>& new2Old) 
    {
        std::vector<T> tmp(std::move(inOut));
        inOut.resize(new2Old.size());
        gather(new2Old.begin(), new2Old.end(), tmp.begin(), inOut.begin());
    }

    template <typename T>
    inline  T   atomicAdd(T& target, T add)
    {
        std::atomic<T>& tar = reinterpret_cast<std::atomic<T>&>(target);
        T old_val = tar.load();
        while (!tar.compare_exchange_weak(old_val, old_val + add,std::memory_order_seq_cst)) 
        {}
        return old_val;
    }

    template <>
    inline  int  atomicAdd(int& target, int add) 
    {
        std::atomic<int>& tar = reinterpret_cast<std::atomic<int>&>(target);
        int old_val = tar.fetch_add(add, std::memory_order_seq_cst);
        return old_val;
    }

    template <typename T>
    class   ConcurrentSharedPtr 
    {
    public:
        ConcurrentSharedPtr(T value) : _impl(std::make_shared<T>(value)) 
        {}
        ConcurrentSharedPtr(const ConcurrentSharedPtr<T>& other)
            : _impl(other._impl), _mutex(other.mutex) 
        {}
        class SharedPtrGuard 
        {
        public:
            SharedPtrGuard(std::recursive_mutex* mutex, T* content)
                : _mutex(mutex), _content(content) 
            {
                mutex->lock();
            }
            ~SharedPtrGuard() { _mutex->unlock(); }

            T& operator*()  { return *_content;  }
            T* operator->() { return _content;   }

        private:
            std::recursive_mutex*   _mutex;
            T*                      _content;
        };
        SharedPtrGuard  GetGuard()  { return SharedPtrGuard(_mutex.get(), _impl.get()); };
        unsigned int    UseCount()  { return _impl.use_count(); };

    private:
        std::shared_ptr<T> _impl;
        std::shared_ptr<std::recursive_mutex> _mutex =   std::make_shared<std::recursive_mutex>();
    };

    template <typename I = int, typename R = unsigned char>
    struct  UnionFind 
    {
        using   IType   =   I;
        using   RType   =   R;
        TArray<I> _parents;
        // we do union by rank
        // note that we shift rank by 1, rank 0 means it is not connected to anything
        // else
        TArray<R> _ranks;

        UnionFind(I numNodes) : _parents(numNodes), _ranks(numNodes, 0) 
        {
            sequence(_parents.begin(), _parents.end());
        }

        inline  I   find(I x) 
        {
            while (_parents[x] != x) 
            {
                _parents[x] = _parents[_parents[x]];
                x = _parents[x];
            }
            return x;
        }

        inline  void unionXY(I x, I y) 
        {
            if (x == y) return;
            if (_ranks[x] == 0) _ranks[x] = 1;
            if (_ranks[y] == 0) _ranks[y] = 1;
            x = find(x);
            y = find(y);
            if (x == y) return;
            if (_ranks[x] < _ranks[y]) std::swap(x, y);
            if (_ranks[x] == _ranks[y]) _ranks[x]++;
            _parents[y] = x;
        }

        inline  I   connectedComponents(std::vector<I>& components) 
        {
            components.resize(_parents.size());
            I lonelyNodes = 0;
            std::unordered_map<I, I> toLabel;
            for (size_t i = 0; i < _parents.size(); ++i) 
            {
                // we optimize for connected component of size 1
                // no need to put them into the hashmap
                if (_ranks[i] == 0) 
                {
                    components[i] = static_cast<I>(toLabel.size()) + lonelyNodes++;
                    continue;
                }
                _parents[i] =   find(static_cast<I>(i));
                auto iter = toLabel.find(_parents[i]);
                if (iter == toLabel.end()) 
                {
                    I s = static_cast<I>(toLabel.size()) + lonelyNodes;
                    toLabel.insert(std::make_pair(_parents[i], s));
                    components[i] = s;
                } 
                else 
                {
                    components[i] = iter->second;
                }
            }
            return (int)toLabel.size() + lonelyNodes;
        }
    };

    template <typename T>
    struct Identity 
    {
        inline  T operator()(T v) const { return v; }
    };

    template <typename T>
    struct Negate 
    {
        inline  T operator()(T v) const { return -v; }
    };

    /**
     * Determines if the three points are wound counter-clockwise, clockwise, or
     * colinear within the specified tolerance.
     *
     * @param p0 First point
     * @param p1 Second point
     * @param p2 Third point
     * @param tol Tolerance value for colinearity
     * @return int, like Signum, this returns 1 for isCCW, -1 for CW, and 0 if within
     * tol of colinear.
     */
    inline int isCCW(vec2 p0, vec2 p1, vec2 p2, double tol) 
    {
        vec2    v1      =   p1 - p0;
        vec2    v2      =   p2 - p0;
        double  area    =   fma(v1.x, v2.y, -v1.y * v2.x);
        double  base2   =   glm::max(glm::dot(v1, v1), glm::dot(v2, v2));
        if (area * area * 4 <= base2 * tol * tol)
            return 0;
        else
            return area > 0 ? 1 : -1;
    }

    inline mat4 Mat4(mat3x4 a) 
    {
        return mat4({a[0], 0}, {a[1], 0}, {a[2], 0}, {a[3], 1});
    }
    inline mat3 Mat3(mat2x3 a) 
    { 
        return mat3({a[0], 0}, {a[1], 0}, {a[2], 1}); 
    }
}


