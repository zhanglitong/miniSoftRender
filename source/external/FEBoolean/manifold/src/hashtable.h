#pragma     once
#include    <stdint.h>
#include    <atomic>
#include    "./utils.h"
#include    "manifold/vec.h"

namespace 
{
    using   Uint64  =    unsigned long long int;
    typedef Uint64  (*hash_fun_t)(Uint64);
    inline constexpr Uint64 kOpen = std::numeric_limits<Uint64>::max();

    template <typename T>
    T   atomicCAS(T& target, T compare, T val) 
    {
      std::atomic<T>& tar = reinterpret_cast<std::atomic<T>&>(target);
      tar.compare_exchange_strong(compare, val, std::memory_order_acq_rel);
      return compare;
    }

    template <typename T>
    void atomicStore(T& target, T val) 
    {
      std::atomic<T>& tar = reinterpret_cast<std::atomic<T>&>(target);
      // release is good enough, although not really something general
      tar.store(val, std::memory_order_release);
    }

    template <typename T>
    T   atomicLoad(const T& target) 
    {
      const std::atomic<T>& tar = reinterpret_cast<const std::atomic<T>&>(target);
      // acquire is good enough, although not general
      return tar.load(std::memory_order_acquire);
    }

    // https://stackoverflow.com/questions/664014/what-integer-hash-function-are-good-that-accepts-an-integer-hash-key
    inline Uint64 hash64bit(Uint64 x) {
      x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
      x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
      x = x ^ (x >> 31);
      return x;
    }
}

namespace manifold 
{
    template <typename V, hash_fun_t H = hash64bit>
    class   HashTableD
    {
     public:
      HashTableD(TArray<Uint64>& keys, TArray<V>& values, std::atomic<size_t>& used,
                 uint32_t step = 1)
          : _step{step}
          , _keys{keys}
          , _values{values}
          , _used{used}
          {}

        int   size() const { return (int)_keys.size(); }

        bool  full() const 
        {
            return _used.load(std::memory_order_relaxed) * 2 > static_cast<size_t>(size());
        }

        void insert(Uint64 key, const V& val) 
        {
          uint32_t idx = H(key) & (size() - 1);
            while (1) 
            {
                if (full()) return;
                Uint64& k = _keys[idx];
                const Uint64 found = atomicCAS(k, kOpen, key);
                if (found == kOpen) 
                {
                    _used.fetch_add(1, std::memory_order_relaxed);
                    _values[idx] = val;
                    return;
                }
                if (found == key) return;
                idx = (idx + _step) & (size() - 1);
            }
        }

        V& operator[](Uint64 key)
        {
            uint32_t idx = H(key) & (size() - 1);
            while (1) 
            {
                const Uint64 k = atomicLoad(_keys[idx]);
                if (k == key || k == kOpen) 
                {
                  return _values[idx];
                }
                idx = (idx + _step) & (size() - 1);
            }
        }

        const V& operator[](Uint64 key) const 
        {
            uint32_t idx = H(key) & (size() - 1);
            while (1)
            {
                const Uint64 k = atomicLoad(_keys[idx]);
                if (k == key || k == kOpen) 
                {
                  return _values[idx];
                }
                idx = (idx + _step) & (size() - 1);
            }
        }

        Uint64    keyAt(int idx) const { return atomicLoad(_keys[idx]); }
        V&        at(int idx) { return _values[idx]; }
        const V&  at(int idx) const { return _values[idx]; }

    private:
        uint32_t            _step;
        TArrayView<Uint64>  _keys;
        TArrayView<V>       _values;
        std::atomic<size_t>&_used;
    };

    template <typename V, hash_fun_t H = hash64bit>
    class   HashTable 
    {
    public:
        HashTable(size_t size, uint32_t step = 1)
          : _keys{size == 0 ? 0 : 1_uz << (int)ceil(log2(size)), kOpen},
            _values{size == 0 ? 0 : 1_uz << (int)ceil(log2(size)), {}},
            _step(step) 
        {}

        HashTable(const HashTable& other)
          : _keys(other._keys), _values(other._values), _step(other._step) 
        {
            _used.store(other._used.load());
        }

        HashTable& operator=(const HashTable& other) 
        {
            if (this == &other) return *this;
            _keys = other._keys;
            _values = other._values;
            _used.store(other._used.load());
            _step = other._step;
            return *this;
        }

        HashTableD<V, H> D() { return {_keys, _values, _used, _step}; }

        int       entries() const { return (int)_used.load(std::memory_order_relaxed); }

        size_t    size() const { return _keys.size(); }

        bool      full() const 
        {
            return _used.load(std::memory_order_relaxed) * 2 > size();
        }

        double filledFraction() const 
        {
            return static_cast<double>(_used.load(std::memory_order_relaxed)) / size();
        }

        TArray<V>&        getValueStore() { return _values; }

        static Uint64     open() { return kOpen; }

     private:
      TArray<Uint64>        _keys;
      TArray<V>             _values;
      std::atomic<size_t>   _used   =   0;
      uint32_t              _step;
    };
}
