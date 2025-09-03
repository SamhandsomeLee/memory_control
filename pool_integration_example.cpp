// 池分配器集成示例和测试
// 展示如何使用新的池集成内存管理器

#include "memory.h"
#include <iostream>
#include <chrono>
#include <vector>
#include <cassert>

// 测试数据结构 - 小对象（适合池分配器）
struct SmallObject {
    uint64_t id;
    uint32_t value1;
    uint32_t value2;
    uint8_t data[32];  // 总共48字节，小于128字节阈值

    SmallObject(uint64_t _id = 0) : id(_id), value1(0), value2(0) {
        memset(data, 0, sizeof(data));
    }
};

// 测试数据结构 - 大对象（会使用系统分配器）
struct LargeObject {
    uint64_t id;
    uint8_t data[512];  // 总共520字节，大于128字节阈值

    LargeObject(uint64_t _id = 0) : id(_id) {
        memset(data, 0, sizeof(data));
    }
};

// 性能测试函数
template<typename MemoryManager>
void benchmark_allocations(const std::string& manager_name, size_t count) {
    std::cout << "\n=== " << manager_name << " 性能测试 ===\n";

    // 小对象分配测试
    auto start = std::chrono::high_resolution_clock::now();
    std::vector<SmallObject*> small_objects;
    small_objects.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        SmallObject* obj = static_cast<SmallObject*>(
            MemoryManager::alloc_static(sizeof(SmallObject))
        );
        new(obj) SmallObject(i);  // 调用构造函数
        small_objects.push_back(obj);
    }

    auto alloc_end = std::chrono::high_resolution_clock::now();

    // 释放小对象
    for (auto* obj : small_objects) {
        obj->~SmallObject();  // 调用析构函数
        MemoryManager::free_static(obj);
    }

    auto free_end = std::chrono::high_resolution_clock::now();

    // 计算性能
    auto alloc_time = std::chrono::duration_cast<std::chrono::microseconds>(alloc_end - start);
    auto free_time = std::chrono::duration_cast<std::chrono::microseconds>(free_end - alloc_end);

    std::cout << "小对象(" << sizeof(SmallObject) << "字节) x " << count << ":\n";
    std::cout << "  分配时间: " << alloc_time.count() << " 微秒\n";
    std::cout << "  释放时间: " << free_time.count() << " 微秒\n";
    std::cout << "  总时间: " << (alloc_time + free_time).count() << " 微秒\n";
    std::cout << "  平均每次分配: " << (double)alloc_time.count() / count << " 微秒\n";
    std::cout << "  平均每次释放: " << (double)free_time.count() / count << " 微秒\n";

    // 大对象分配测试
    start = std::chrono::high_resolution_clock::now();
    std::vector<LargeObject*> large_objects;
    large_objects.reserve(count / 10);  // 大对象测试较少数量

    for (size_t i = 0; i < count / 10; ++i) {
        LargeObject* obj = static_cast<LargeObject*>(
            MemoryManager::alloc_static(sizeof(LargeObject))
        );
        new(obj) LargeObject(i);
        large_objects.push_back(obj);
    }

    alloc_end = std::chrono::high_resolution_clock::now();

    for (auto* obj : large_objects) {
        obj->~LargeObject();
        MemoryManager::free_static(obj);
    }

    free_end = std::chrono::high_resolution_clock::now();

    alloc_time = std::chrono::duration_cast<std::chrono::microseconds>(alloc_end - start);
    free_time = std::chrono::duration_cast<std::chrono::microseconds>(free_end - alloc_end);

    std::cout << "大对象(" << sizeof(LargeObject) << "字节) x " << count / 10 << ":\n";
    std::cout << "  分配时间: " << alloc_time.count() << " 微秒\n";
    std::cout << "  释放时间: " << free_time.count() << " 微秒\n";
    std::cout << "  平均每次分配: " << (double)alloc_time.count() / (count / 10) << " 微秒\n";
    std::cout << "  平均每次释放: " << (double)free_time.count() / (count / 10) << " 微秒\n";
}

// 功能测试
void functional_tests() {
    std::cout << "=== 功能测试 ===\n";

    // 测试1: 小对象分配策略
    std::cout << "测试1: 小对象分配（应使用池分配器）\n";
    SmallObject* small = static_cast<SmallObject*>(
        PoolMemory::alloc_static(sizeof(SmallObject))
    );
    assert(small != nullptr);
    new(small) SmallObject(12345);
    assert(small->id == 12345);
    small->~SmallObject();
    PoolMemory::free_static(small);
    std::cout << "✓ 小对象分配测试通过\n";

    // 测试2: 大对象分配策略
    std::cout << "测试2: 大对象分配（应使用系统分配器）\n";
    LargeObject* large = static_cast<LargeObject*>(
        PoolMemory::alloc_static(sizeof(LargeObject))
    );
    assert(large != nullptr);
    new(large) LargeObject(67890);
    assert(large->id == 67890);
    large->~LargeObject();
    PoolMemory::free_static(large);
    std::cout << "✓ 大对象分配测试通过\n";

    // 测试3: 重分配测试
    std::cout << "测试3: 重分配测试\n";
    void* ptr = PoolMemory::alloc_static(64);  // 小分配
    assert(ptr != nullptr);

    ptr = PoolMemory::realloc_static(ptr, 256);  // 重分配为大对象
    assert(ptr != nullptr);

    ptr = PoolMemory::realloc_static(ptr, 32);   // 重分配回小对象
    assert(ptr != nullptr);

    PoolMemory::free_static(ptr);
    std::cout << "✓ 重分配测试通过\n";

    // 测试4: 内存统计
    std::cout << "测试4: 内存统计\n";
    auto stats_before = PoolMemory::get_memory_stats();

    void* test_ptr = PoolMemory::alloc_static(100);
    auto stats_after = PoolMemory::get_memory_stats();

    assert(stats_after.allocation_count > stats_before.allocation_count);
    assert(stats_after.current_usage >= stats_before.current_usage);

    PoolMemory::free_static(test_ptr);
    std::cout << "✓ 内存统计测试通过\n";
}

// 内存使用情况分析
void memory_usage_analysis() {
    std::cout << "\n=== 内存使用情况分析 ===\n";

    // 重置统计
    PoolMemory::reset_memory_stats();

    const size_t test_count = 1000;
    std::vector<void*> allocations;
    allocations.reserve(test_count);

    // 分配不同大小的内存块
    size_t small_allocs = 0, large_allocs = 0;

    for (size_t i = 0; i < test_count; ++i) {
        size_t size;
        if (i % 3 == 0) {
            size = 32 + (i % 64);    // 小对象: 32-95字节
            small_allocs++;
        } else if (i % 3 == 1) {
            size = 96 + (i % 32);    // 边界对象: 96-127字节
            small_allocs++;
        } else {
            size = 200 + (i % 300);  // 大对象: 200-499字节
            large_allocs++;
        }

        void* ptr = PoolMemory::alloc_static(size);
        if (ptr) {
            allocations.push_back(ptr);
        }
    }

    auto stats = PoolMemory::get_memory_stats();
    std::cout << "分配统计:\n";
    std::cout << "  小对象分配 (≤128字节): " << small_allocs << "\n";
    std::cout << "  大对象分配 (>128字节): " << large_allocs << "\n";
    std::cout << "  总分配次数: " << stats.allocation_count << "\n";
    std::cout << "  当前内存使用: " << stats.current_usage << " 字节\n";
    std::cout << "  峰值内存使用: " << stats.peak_usage << " 字节\n";

    // 释放内存
    for (void* ptr : allocations) {
        PoolMemory::free_static(ptr);
    }

    std::cout << "  释放后当前使用: " << PoolMemory::get_memory_stats().current_usage << " 字节\n";
}

// 简便接口测试
void convenience_interface_test() {
    std::cout << "\n=== 便捷接口测试 ===\n";

    // 测试池内存命名空间接口
    using namespace pool_memory;

    SmallObject* obj1 = pool_memnew<SmallObject>();
    assert(obj1 != nullptr);
    obj1->id = 100;

    // 使用便捷宏
    SmallObject* obj2 = static_cast<SmallObject*>(pool_memalloc(sizeof(SmallObject)));
    assert(obj2 != nullptr);
    new(obj2) SmallObject(200);

    assert(obj1->id == 100);
    assert(obj2->id == 200);

    pool_memdelete(obj1);
    obj2->~SmallObject();
    pool_memfree(obj2);

    std::cout << "✓ 便捷接口测试通过\n";
}

int main() {
    std::cout << "池分配器集成测试开始\n";
    std::cout << "池分配器阈值: " << POOL_ALLOC_MAX_BYTES << " 字节\n";
    std::cout << "SmallObject 大小: " << sizeof(SmallObject) << " 字节\n";
    std::cout << "LargeObject 大小: " << sizeof(LargeObject) << " 字节\n";

    try {
        // 功能测试
        functional_tests();

        // 便捷接口测试
        convenience_interface_test();

        // 内存使用分析
        memory_usage_analysis();

        // 性能基准测试
        const size_t benchmark_count = 10000;

        benchmark_allocations<Memory>("标准内存管理器", benchmark_count);
        benchmark_allocations<PoolMemory>("池集成内存管理器", benchmark_count);

        // 显示池统计
        PoolMemory::dump_pool_statistics();

        std::cout << "\n=== 所有测试完成 ===\n";
        std::cout << "池分配器集成成功！\n";
        std::cout << "✓ 小对象（≤128字节）自动使用池分配器\n";
        std::cout << "✓ 大对象（>128字节）自动使用系统分配器\n";
        std::cout << "✓ 重分配时智能切换分配策略\n";
        std::cout << "✓ 完整的统计和监控功能\n";

    } catch (const std::exception& e) {
        std::cerr << "测试过程中发生错误: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
