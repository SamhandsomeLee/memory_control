// Portable pool allocator implementation

#include <new>
#include <cstddef>
#include <mutex>
#include <atomic>
#include <cstdlib>

#include "portable_pool_allocator.h"

namespace portable
{

  // Static storage definitions
  pool_alloc_base::_Obj* volatile pool_alloc_base::_S_free_list[_S_free_list_size];
  char* pool_alloc_base::_S_start_free = nullptr;
  char* pool_alloc_base::_S_end_free = nullptr;
  pool_alloc_base::size_t pool_alloc_base::_S_heap_size = 0;

  static std::mutex& get_pool_mutex()
  {
    static std::mutex m;
    return m;
  }

  std::mutex& pool_alloc_base::_S_mutex()
  {
    return get_pool_mutex();
  }

  char*
  pool_alloc_base::_M_allocate_chunk(size_t __n, int& __nobjs)
  {
    char* __result;
    size_t __total_bytes = __n * __nobjs;
    size_t __bytes_left = static_cast<size_t>(_S_end_free - _S_start_free);

    if (__bytes_left >= __total_bytes)
    {
      __result = _S_start_free;
      _S_start_free += __total_bytes;
      return __result;
    }
    else if (__bytes_left >= __n)
    {
      __nobjs = static_cast<int>(__bytes_left / __n);
      __total_bytes = __n * __nobjs;
      __result = _S_start_free;
      _S_start_free += __total_bytes;
      return __result;
    }
    else
    {
      if (__bytes_left > 0)
      {
        _Obj* volatile* __free_list = _M_get_free_list(__bytes_left);
        (reinterpret_cast<_Obj*>(_S_start_free))->_M_free_list_link = *__free_list;
        *__free_list = reinterpret_cast<_Obj*>(_S_start_free);
      }

      size_t __bytes_to_get = (2 * __total_bytes + _M_round_up(_S_heap_size >> 4));
      try
      {
        _S_start_free = static_cast<char*>(::operator new(__bytes_to_get));
      }
      catch (const std::bad_alloc&)
      {
        size_t __i = __n;
        for (; __i <= static_cast<size_t>(_S_max_bytes); __i += static_cast<size_t>(_S_align))
        {
          _Obj* volatile* __free_list = _M_get_free_list(__i);
          _Obj* __p = *__free_list;
          if (__p != nullptr)
          {
            *__free_list = __p->_M_free_list_link;
            _S_start_free = reinterpret_cast<char*>(__p);
            _S_end_free = _S_start_free + __i;
            return _M_allocate_chunk(__n, __nobjs);
          }
        }
        _S_start_free = _S_end_free = nullptr;
        throw; // rethrow
      }
      _S_heap_size += __bytes_to_get;
      _S_end_free = _S_start_free + __bytes_to_get;
      return _M_allocate_chunk(__n, __nobjs);
    }
  }

  void*
  pool_alloc_base::_M_refill(size_t __n)
  {
    int __nobjs = 20;
    char* __chunk = _M_allocate_chunk(__n, __nobjs);
    _Obj* volatile* __free_list;
    _Obj* __result;
    _Obj* __current_obj;
    _Obj* __next_obj;

    if (__nobjs == 1)
      return __chunk;
    __free_list = _M_get_free_list(__n);

    __result = reinterpret_cast<_Obj*>(__chunk);
    *__free_list = __next_obj = reinterpret_cast<_Obj*>(__chunk + __n);
    for (int __i = 1;; ++__i)
    {
      __current_obj = __next_obj;
      __next_obj = reinterpret_cast<_Obj*>(reinterpret_cast<char*>(__next_obj) + __n);
      if (__nobjs - 1 == __i)
      {
        __current_obj->_M_free_list_link = nullptr;
        break;
      }
      else
        __current_obj->_M_free_list_link = __next_obj;
    }
    return __result;
  }

  template<typename _Tp>
  std::atomic<int> pool_allocator<_Tp>::_S_force_new{};

  // Explicit instantiations for common types (optional)
  template class pool_allocator<char>;
  template class pool_allocator<wchar_t>;

} // namespace portable


