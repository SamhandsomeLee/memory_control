// Portable pool allocator -*- C++ -*-

// A minimal, portable adaptation of libstdc++ __pool_alloc that
// removes dependencies on <bits/*> and <ext/*>, using only the C++
// standard library. Intended for embedding in projects outside
// libstdc++.

#ifndef PORTABLE_POOL_ALLOCATOR_H
#define PORTABLE_POOL_ALLOCATOR_H 1

#include <cstddef>
#include <new>
#include <cstdlib>
#include <type_traits>
#include <atomic>
#include <mutex>

// Configuration macros:
// Set POOL_ALLOC_MAX_BYTES to override the maximum pooled size.
// Defaults to 128. Set to 256 to expand pooling range.
#ifndef POOL_ALLOC_MAX_BYTES
#define POOL_ALLOC_MAX_BYTES 128
#endif

namespace portable
{

  class pool_alloc_base
  {
    typedef std::size_t size_t;
  protected:
    enum { _S_align = 8 };
    enum { _S_max_bytes = POOL_ALLOC_MAX_BYTES };
    enum { _S_free_list_size = (size_t)_S_max_bytes / (size_t)_S_align };

    union _Obj
    {
      union _Obj* _M_free_list_link;
      char        _M_client_data[1];
    };

    static _Obj* volatile         _S_free_list[_S_free_list_size];

    static char*                  _S_start_free;
    static char*                  _S_end_free;
    static size_t                 _S_heap_size;

    static std::mutex&            _S_mutex();

    size_t _M_round_up(size_t __bytes)
    { return ((__bytes + (size_t)_S_align - 1) & ~((size_t)_S_align - 1)); }

    _Obj* volatile* _M_get_free_list(size_t __bytes) noexcept
    {
      size_t __i = ((__bytes + (size_t)_S_align - 1) / (size_t)_S_align - 1);
      return _S_free_list + __i;
    }

    void* _M_refill(size_t __n);
    char* _M_allocate_chunk(size_t __n, int& __nobjs);
  };

  template<typename _Tp>
  class pool_allocator : private pool_alloc_base
  {
  private:
    static std::atomic<int> _S_force_new;

  public:
    typedef std::size_t     size_type;
    typedef std::ptrdiff_t  difference_type;
    typedef _Tp*            pointer;
    typedef const _Tp*      const_pointer;
    typedef _Tp&            reference;
    typedef const _Tp&      const_reference;
    typedef _Tp             value_type;

    template<typename _Tp1>
      struct rebind { typedef pool_allocator<_Tp1> other; };

    pool_allocator() noexcept {}
    pool_allocator(const pool_allocator&) noexcept {}
    template<typename _Tp1>
    pool_allocator(const pool_allocator<_Tp1>&) noexcept {}
    ~pool_allocator() noexcept {}

    pointer address(reference __x) const noexcept { return std::addressof(__x); }
    const_pointer address(const_reference __x) const noexcept { return std::addressof(__x); }

    size_type max_size() const noexcept { return std::size_t(-1) / sizeof(_Tp); }

    template<typename _Up, typename... _Args>
    void construct(_Up* __p, _Args&&... __args)
    { ::new((void*)__p) _Up(std::forward<_Args>(__args)...); }

    template<typename _Up>
    void destroy(_Up* __p) { __p->~_Up(); }

    [[nodiscard]] pointer allocate(size_type __n, const void* = nullptr)
    {
      using std::size_t;
      pointer __ret = nullptr;
      if (__n != 0)
      {
        if (__n > this->max_size())
          throw std::bad_alloc();

        const size_t __bytes = __n * sizeof(_Tp);

#if defined(__cpp_aligned_new) && __cpp_aligned_new >= 201606L
        if (alignof(_Tp) > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
        {
          std::align_val_t __al = std::align_val_t(alignof(_Tp));
          return static_cast<_Tp*>(::operator new(__bytes, __al));
        }
#endif

        int expected = 0;
        if (_S_force_new.compare_exchange_strong(expected, (std::getenv("GLIBCXX_FORCE_NEW") ? 1 : -1))) {
          // initialized from env once
        }

        if (__bytes > size_t(_S_max_bytes) || _S_force_new.load() > 0)
          __ret = static_cast<_Tp*>(::operator new(__bytes));
        else
        {
          _Obj* volatile* __free_list = _M_get_free_list(__bytes);
          std::lock_guard<std::mutex> sentry(_S_mutex());
          _Obj* __restrict__ __result = *__free_list;
          if (__result == nullptr)
            __ret = static_cast<_Tp*>(_M_refill(_M_round_up(__bytes)));
          else
          {
            *__free_list = __result->_M_free_list_link;
            __ret = reinterpret_cast<_Tp*>(__result);
          }
          if (__ret == nullptr)
            throw std::bad_alloc();
        }
      }
      return __ret;
    }

    void deallocate(pointer __p, size_type __n)
    {
      using std::size_t;
      if (__n != 0 && __p != nullptr)
      {
#if defined(__cpp_aligned_new) && __cpp_aligned_new >= 201606L
        if (alignof(_Tp) > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
        {
          ::operator delete(__p, std::align_val_t(alignof(_Tp)));
          return;
        }
#endif
        const size_t __bytes = __n * sizeof(_Tp);
        if (__bytes > static_cast<size_t>(_S_max_bytes) || _S_force_new.load() > 0)
          ::operator delete(__p);
        else
        {
          _Obj* volatile* __free_list = _M_get_free_list(__bytes);
          _Obj* __q = reinterpret_cast<_Obj*>(__p);
          std::lock_guard<std::mutex> sentry(_S_mutex());
          __q->_M_free_list_link = *__free_list;
          *__free_list = __q;
        }
      }
    }
  };

} // namespace portable

#endif // PORTABLE_POOL_ALLOCATOR_H


