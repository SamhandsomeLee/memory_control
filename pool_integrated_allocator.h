/**************************************************************************/
/*  pool_integrated_allocator.h                                          */
/**************************************************************************/
/*  Independent Memory Management Module                                  */
/*  Pool allocator integration with hybrid allocation strategy           */
/**************************************************************************/

#pragma once

#include "platform_defines.h"
#include "error_handling.h"
#include "memory_config.h"
#include "memory_tracker.h"
#include "portable_pool_allocator.h"
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>

// Forward declaration
template<typename Config = DefaultConfig>
class PoolIntegratedManager;

// Pool allocation configuration
struct PoolAllocationConfig {
    static constexpr memory_size_t POOL_THRESHOLD = POOL_ALLOC_MAX_BYTES;
    static constexpr memory_size_t LARGE_ALLOCATION_THRESHOLD = 1024 * 1024; // 1MB for very large allocations
    static constexpr bool FORCE_POOL_ALIGNMENT = true; // Force 8-byte alignment for pool allocations
};

// Allocation strategy enum
enum class AllocationStrategy {
    POOL_ALLOCATOR,    // Use pool allocator (≤128 bytes)
    SYSTEM_ALLOCATOR,  // Use system allocator (>128 bytes)
    ALIGNED_ALLOCATOR  // Use aligned allocator (special alignment requirements)
};

// Pool-integrated memory manager
template<typename Config>
class PoolIntegratedManager {
public:
    using TrackerType = MemoryTrackerType<Config>;
    using PoolAllocator = portable::pool_allocator<memory_uint8_t>;

    // Memory layout constants from config
    static constexpr memory_size_t SIZE_OFFSET = Config::SIZE_OFFSET;
    static constexpr memory_size_t ELEMENT_OFFSET = Config::ELEMENT_OFFSET;
    static constexpr memory_size_t DATA_OFFSET = Config::DATA_OFFSET;
    static constexpr memory_size_t POOL_THRESHOLD = PoolAllocationConfig::POOL_THRESHOLD;

private:
    // Static pool allocator instance
    static PoolAllocator pool_allocator_;

    // Strategy selection logic
    static constexpr AllocationStrategy select_strategy(memory_size_t p_bytes, bool p_pad_align) {
        // Calculate total size needed (including padding if required)
        memory_size_t total_size = p_bytes;
        if (should_use_padding(p_pad_align)) {
            total_size += DATA_OFFSET;
        }

        // Use pool allocator for small allocations
        if (total_size <= POOL_THRESHOLD) {
            return AllocationStrategy::POOL_ALLOCATOR;
        }

        return AllocationStrategy::SYSTEM_ALLOCATOR;
    }

    // Internal helper to check if we should use padding
    static constexpr bool should_use_padding(bool p_pad_align) {
        if constexpr (Config::PADDING_POLICY == MemoryPaddingPolicy::NONE) {
            return false;
        }
        else if constexpr (Config::PADDING_POLICY == MemoryPaddingPolicy::ALWAYS) {
            return true;
        }
        else if constexpr (Config::PADDING_POLICY == MemoryPaddingPolicy::DEBUG_ONLY) {
            return MEMORY_DEBUG_ENABLED;
        }
        else {
            return p_pad_align;
        }
    }

    // Pool allocation implementation
    template<bool p_ensure_zero = false>
    static void* alloc_pool(memory_size_t p_bytes, bool p_pad_align) {
        const bool prepad = should_use_padding(p_pad_align);
        memory_size_t alloc_size = prepad ? (p_bytes + DATA_OFFSET) : p_bytes;

        // For pool allocator, we need to allocate in chunks that fit the pool's alignment
        // Round up to pool's alignment boundary
        memory_size_t pool_size = ((alloc_size + 7) & ~7); // 8-byte aligned

        // Ensure we don't exceed pool threshold
        if (pool_size > POOL_THRESHOLD) {
            pool_size = POOL_THRESHOLD;
        }

        void* mem = nullptr;
        try {
            // Allocate from pool (always allocate in pool-aligned chunks)
            memory_uint8_t* pool_mem = pool_allocator_.allocate(pool_size);
            mem = static_cast<void*>(pool_mem);

            // Zero-initialize if requested
            if constexpr (p_ensure_zero) {
                std::memset(mem, 0, pool_size);
            }
        }
        catch (const std::bad_alloc&) {
            // Pool allocation failed, return nullptr
            return nullptr;
        }

        MEMORY_ERR_FAIL_NULL_V(mem, static_cast<void*>(nullptr));

        if (prepad) {
            memory_uint8_t* s8 = static_cast<memory_uint8_t*>(mem);
            memory_uint64_t* s = reinterpret_cast<memory_uint64_t*>(s8 + SIZE_OFFSET);
            *s = p_bytes;

            // Track allocation
            TrackerType::track_allocation(p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

            return s8 + DATA_OFFSET;
        }
        else {
            // Track allocation
            TrackerType::track_allocation(p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

            return mem;
        }
    }

    // System allocation implementation (fallback to original)
    template<bool p_ensure_zero = false>
    static void* alloc_system(memory_size_t p_bytes, bool p_pad_align) {
        const bool prepad = should_use_padding(p_pad_align);

        void* mem;
        if constexpr (p_ensure_zero) {
            mem = std::calloc(1, p_bytes + (prepad ? DATA_OFFSET : 0));
        }
        else {
            mem = std::malloc(p_bytes + (prepad ? DATA_OFFSET : 0));
        }

        MEMORY_ERR_FAIL_NULL_V(mem, static_cast<void*>(nullptr));

        if (prepad) {
            memory_uint8_t* s8 = static_cast<memory_uint8_t*>(mem);
            memory_uint64_t* s = reinterpret_cast<memory_uint64_t*>(s8 + SIZE_OFFSET);
            *s = p_bytes;

            // Track allocation
            TrackerType::track_allocation(p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

            return s8 + DATA_OFFSET;
        }
        else {
            // Track allocation
            TrackerType::track_allocation(p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

            return mem;
        }
    }

    // Get size from padded memory
    static MEMORY_ALWAYS_INLINE memory_uint64_t* get_size_ptr(memory_uint8_t* p_mem) {
        return reinterpret_cast<memory_uint64_t*>(p_mem + SIZE_OFFSET);
    }

    // Get element count from padded memory
    static MEMORY_ALWAYS_INLINE memory_uint64_t* get_element_count_ptr(memory_uint8_t* p_ptr) {
        return reinterpret_cast<memory_uint64_t*>(p_ptr - DATA_OFFSET + ELEMENT_OFFSET);
    }

public:
    // Core allocation function with automatic strategy selection
    template<bool p_ensure_zero = false>
    static void* alloc_static(memory_size_t p_bytes, bool p_pad_align = false) {
        AllocationStrategy strategy = select_strategy(p_bytes, p_pad_align);

        switch (strategy) {
            case AllocationStrategy::POOL_ALLOCATOR:
                return alloc_pool<p_ensure_zero>(p_bytes, p_pad_align);

            case AllocationStrategy::SYSTEM_ALLOCATOR:
            default:
                return alloc_system<p_ensure_zero>(p_bytes, p_pad_align);
        }
    }

    // Zero-initialized allocation
    static MEMORY_FORCE_INLINE void* alloc_static_zeroed(memory_size_t p_bytes, bool p_pad_align = false) {
        return alloc_static<true>(p_bytes, p_pad_align);
    }

    // Reallocation with strategy detection
    static void* realloc_static(void* p_memory, memory_size_t p_bytes, bool p_pad_align = false) {
        if (p_memory == nullptr) {
            return alloc_static(p_bytes, p_pad_align);
        }

        memory_uint8_t* mem = static_cast<memory_uint8_t*>(p_memory);
        const bool prepad = should_use_padding(p_pad_align);
        memory_size_t old_size = 0;

        // Determine the old allocation strategy
        if (prepad) {
            mem -= DATA_OFFSET;
            memory_uint64_t* s = get_size_ptr(mem);
            old_size = *s;
        }

        // Determine strategies for old and new allocations
        AllocationStrategy old_strategy = select_strategy(old_size, p_pad_align);
        AllocationStrategy new_strategy = select_strategy(p_bytes, p_pad_align);

        // If strategies match and it's a system allocation, use realloc
        if (old_strategy == new_strategy && new_strategy == AllocationStrategy::SYSTEM_ALLOCATOR) {
            // Track reallocation
            TrackerType::track_reallocation(old_size, p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

            if (p_bytes == 0) {
                std::free(prepad ? mem : p_memory);
                return nullptr;
            }

            void* new_mem = std::realloc(prepad ? mem : p_memory,
                                       p_bytes + (prepad ? DATA_OFFSET : 0));
            MEMORY_ERR_FAIL_NULL_V(new_mem, static_cast<void*>(nullptr));

            if (prepad) {
                memory_uint8_t* s8 = static_cast<memory_uint8_t*>(new_mem);
                memory_uint64_t* s = get_size_ptr(s8);
                *s = p_bytes;
                return s8 + DATA_OFFSET;
            }

            return new_mem;
        }

        // Different strategies or pool allocation - allocate new and copy
        void* new_ptr = alloc_static(p_bytes, p_pad_align);
        if (new_ptr && old_size > 0) {
            memory_size_t copy_size = (p_bytes < old_size) ? p_bytes : old_size;
            std::memcpy(new_ptr, p_memory, copy_size);
        }

        // Track reallocation
        TrackerType::track_reallocation(old_size, p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

        // Free old memory
        free_static(p_memory, p_pad_align);

        return new_ptr;
    }

    // Free function with automatic strategy detection
    static void free_static(void* p_ptr, bool p_pad_align = false) {
        MEMORY_ERR_FAIL_NULL(p_ptr);

        memory_uint8_t* mem = static_cast<memory_uint8_t*>(p_ptr);
        const bool prepad = should_use_padding(p_pad_align);
        memory_size_t size = 0;

        if (prepad) {
            mem -= DATA_OFFSET;
            memory_uint64_t* s = get_size_ptr(mem);
            size = *s;
        }

        // Determine allocation strategy
        AllocationStrategy strategy = select_strategy(size, p_pad_align);

        // Track deallocation
        TrackerType::track_deallocation(size, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

        switch (strategy) {
            case AllocationStrategy::POOL_ALLOCATOR: {
                // Calculate the size that was actually allocated from pool
                memory_size_t alloc_size = prepad ? (size + DATA_OFFSET) : size;
                memory_size_t pool_size = ((alloc_size + 7) & ~7); // 8-byte aligned
                if (pool_size > POOL_THRESHOLD) {
                    pool_size = POOL_THRESHOLD;
                }

                memory_uint8_t* pool_mem = prepad ? mem : static_cast<memory_uint8_t*>(p_ptr);
                pool_allocator_.deallocate(pool_mem, pool_size);
                break;
            }

            case AllocationStrategy::SYSTEM_ALLOCATOR:
            default:
                std::free(prepad ? mem : p_ptr);
                break;
        }
    }

    // Aligned allocation functions (always use system allocator)
    static void* alloc_aligned_static(memory_size_t p_bytes, memory_size_t p_alignment) {
        MEMORY_DEV_ASSERT(is_power_of_2(p_alignment));

        void* p1;
        void* p2;

        if ((p1 = std::malloc(p_bytes + p_alignment - 1 + sizeof(memory_uint32_t))) == nullptr) {
            return nullptr;
        }

        p2 = reinterpret_cast<void*>(
            (reinterpret_cast<memory_uintptr_t>(p1) + sizeof(memory_uint32_t) + p_alignment - 1) &
            ~(p_alignment - 1)
        );

        *(static_cast<memory_uint32_t*>(p2) - 1) =
            static_cast<memory_uint32_t>(
                reinterpret_cast<memory_uintptr_t>(p2) - reinterpret_cast<memory_uintptr_t>(p1)
            );

        // Track allocation
        TrackerType::track_allocation(p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

        return p2;
    }

    static void* realloc_aligned_static(void* p_memory, memory_size_t p_bytes, memory_size_t p_prev_bytes, memory_size_t p_alignment) {
        if (p_memory == nullptr) {
            return alloc_aligned_static(p_bytes, p_alignment);
        }

        void* ret = alloc_aligned_static(p_bytes, p_alignment);
        if (ret) {
            std::memcpy(ret, p_memory, p_prev_bytes);
        }

        // Track reallocation
        TrackerType::track_reallocation(p_prev_bytes, p_bytes, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

        free_aligned_static(p_memory);
        return ret;
    }

    static void free_aligned_static(void* p_memory) {
        MEMORY_ERR_FAIL_NULL(p_memory);

        memory_uint32_t offset = *(static_cast<memory_uint32_t*>(p_memory) - 1);
        void* p = reinterpret_cast<void*>(
            static_cast<memory_uint8_t*>(p_memory) - offset
        );

        // Track deallocation (we can't know the size)
        TrackerType::track_deallocation(0, __FILE__, __LINE__, MEMORY_FUNCTION_STR);

        std::free(p);
    }

    // Memory statistics
    static memory_uint64_t get_mem_available() {
        return static_cast<memory_uint64_t>(-1); // 0xFFFF... (unlimited)
    }

    static memory_uint64_t get_mem_usage() {
        return TrackerType::get_current_usage();
    }

    static memory_uint64_t get_mem_max_usage() {
        return TrackerType::get_peak_usage();
    }

    static MemoryStats get_memory_stats() {
        return TrackerType::get_stats();
    }

    static void reset_memory_stats() {
        TrackerType::reset_stats();
    }

    static void dump_memory_allocations() {
        TrackerType::dump_allocations();
    }

    // Pool-specific statistics
    static void dump_pool_statistics() {
        std::string msg = "Pool allocator statistics - Threshold: " +
                         std::to_string(POOL_THRESHOLD) + " bytes";
        _memory_report_error(MemoryErrorType::MEM_WARNING, MEMORY_FUNCTION_STR,
                           __FILE__, __LINE__, msg.c_str());
    }
};

// Static member definitions
template<typename Config>
typename PoolIntegratedManager<Config>::PoolAllocator PoolIntegratedManager<Config>::pool_allocator_{};

// Pool-integrated allocator for default usage
template<typename Config>
class PoolIntegratedAllocator {
public:
    using ManagerType = PoolIntegratedManager<Config>;

    static MEMORY_FORCE_INLINE void* alloc(memory_size_t p_memory) {
        return ManagerType::alloc_static(p_memory, false);
    }

    static MEMORY_FORCE_INLINE void free(void* p_ptr) {
        ManagerType::free_static(p_ptr, false);
    }

    static MEMORY_FORCE_INLINE void* realloc(void* p_ptr, memory_size_t p_memory) {
        return ManagerType::realloc_static(p_ptr, p_memory, false);
    }
};

// Convenience type aliases with pool integration
using PoolMemory = PoolIntegratedManager<DefaultConfig>;
using PoolFastMemory = PoolIntegratedManager<HighPerformanceConfig>;
using PoolDebugMemory = PoolIntegratedManager<DebugConfig>;
using PoolThreadSafeMemory = PoolIntegratedManager<ThreadSafeConfig>;
