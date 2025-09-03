// 柔性数组数据采集结构体内存管理分析
// 评估柔性数组对内存池分配器的影响

#include "memory.h"
#include "memory_interface.h"
#include "portable_pool_allocator.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <atomic>
#include <vector>
#include <cstring>

// 柔性数组数据包结构体
struct FlexibleDataPacket {
    uint64_t timestamp;        // 8字节 - 时间戳
    uint32_t sequence_id;      // 4字节 - 序列号
    uint32_t data_type;        // 4字节 - 数据类型
    uint32_t data_length;      // 4字节 - 实际数据长度
    uint32_t checksum;         // 4字节 - 校验和
    uint8_t  data[];           // 柔性数组 - 可变长度数据
    
    // 计算总大小的静态方法
    static size_t calculate_size(uint32_t data_len) {
        return sizeof(FlexibleDataPacket) + data_len;
    }
    
    // 获取基础结构体大小（不包含柔性数组）
    static constexpr size_t base_size() {
        return sizeof(timestamp) + sizeof(sequence_id) + 
               sizeof(data_type) + sizeof(data_length) + sizeof(checksum);
    }
    
    // 验证基础大小
    static_assert(base_size() == 24, "Base structure should be 24 bytes");
};

// 内存分配策略分析
class FlexibleArrayAnalysis {
public:
    static void analyze_memory_strategy() {
        std::cout << "=== 柔性数组内存分配策略分析 ===\n";
        
        std::cout << "基础结构体信息:\n";
        std::cout << "- 基础大小: " << FlexibleDataPacket::base_size() << " 字节\n";
        std::cout << "- 池分配器限制: " << POOL_ALLOC_MAX_BYTES << " 字节\n";
        
        // 分析不同数据长度的分配策略
        std::vector<uint32_t> test_sizes = {0, 32, 64, 96, 104, 128, 256, 512, 1024};
        
        std::cout << "\n不同数据长度的分配策略:\n";
        std::cout << "数据长度\t总大小\t分配策略\t性能影响\n";
        std::cout << "--------\t------\t--------\t--------\n";
        
        for (uint32_t data_len : test_sizes) {
            size_t total_size = FlexibleDataPacket::calculate_size(data_len);
            bool use_pool = total_size <= POOL_ALLOC_MAX_BYTES;
            
            std::cout << data_len << "\t\t" << total_size << "\t";
            if (use_pool) {
                std::cout << "内存池\t\t高性能";
            } else {
                std::cout << "系统分配\t低性能";
            }
            std::cout << "\n";
        }
        
        // 计算临界点
        uint32_t max_data_for_pool = POOL_ALLOC_MAX_BYTES - FlexibleDataPacket::base_size();
        std::cout << "\n关键信息:\n";
        std::cout << "- 池分配器支持的最大数据长度: " << max_data_for_pool << " 字节\n";
        std::cout << "- 超过此长度将使用系统分配器\n";
        std::cout << "- 建议数据长度范围: 0-" << max_data_for_pool << " 字节\n";
    }
    
    static void performance_comparison() {
        std::cout << "\n=== 性能对比测试 ===\n";
        
        const int test_count = 10000;
        std::vector<uint32_t> test_data_sizes = {32, 64, 96, 128, 256, 512};
        
        for (uint32_t data_size : test_data_sizes) {
            size_t total_size = FlexibleDataPacket::calculate_size(data_size);
            bool use_pool = total_size <= POOL_ALLOC_MAX_BYTES;
            
            std::cout << "\n测试数据长度: " << data_size << " 字节 (总大小: " << total_size << " 字节)\n";
            std::cout << "分配策略: " << (use_pool ? "内存池" : "系统分配") << "\n";
            
            std::vector<FlexibleDataPacket*> packets;
            
            // 分配性能测试
            auto start = std::chrono::high_resolution_clock::now();
            
            for (int i = 0; i < test_count; ++i) {
                FlexibleDataPacket* packet = allocate_flexible_packet(data_size);
                if (packet) {
                    packet->sequence_id = i;
                    packet->data_length = data_size;
                    packets.push_back(packet);
                }
            }
            
            auto alloc_end = std::chrono::high_resolution_clock::now();
            
            // 释放性能测试
            for (FlexibleDataPacket* packet : packets) {
                free_flexible_packet(packet);
            }
            
            auto free_end = std::chrono::high_resolution_clock::now();
            
            // 计算性能指标
            auto alloc_time = std::chrono::duration_cast<std::chrono::microseconds>(alloc_end - start);
            auto free_time = std::chrono::duration_cast<std::chrono::microseconds>(free_end - alloc_end);
            
            std::cout << "- 分配耗时: " << alloc_time.count() << " 微秒\n";
            std::cout << "- 平均分配: " << (double)alloc_time.count() / test_count << " 微秒/包\n";
            std::cout << "- 释放耗时: " << free_time.count() << " 微秒\n";
            std::cout << "- 平均释放: " << (double)free_time.count() / test_count << " 微秒/包\n";
            std::cout << "- 总吞吐量: " << (test_count * 1000000.0) / (alloc_time.count() + free_time.count()) << " 包/秒\n";
        }
    }
    
private:
    // 柔性数组分配函数
    static FlexibleDataPacket* allocate_flexible_packet(uint32_t data_length) {
        size_t total_size = FlexibleDataPacket::calculate_size(data_length);
        
        // 根据大小选择分配策略
        if (total_size <= POOL_ALLOC_MAX_BYTES) {
            // 使用内存池（但需要分配最大池大小以保持一致性）
            FlexibleDataPacket* packet = static_cast<FlexibleDataPacket*>(
                memalloc(POOL_ALLOC_MAX_BYTES));
            if (packet) {
                // 初始化基础字段
                packet->timestamp = 0;
                packet->sequence_id = 0;
                packet->data_type = 0;
                packet->data_length = data_length;
                packet->checksum = 0;
            }
            return packet;
        } else {
            // 使用系统分配器
            FlexibleDataPacket* packet = static_cast<FlexibleDataPacket*>(
                std::malloc(total_size));
            if (packet) {
                // 初始化基础字段
                packet->timestamp = 0;
                packet->sequence_id = 0;
                packet->data_type = 0;
                packet->data_length = data_length;
                packet->checksum = 0;
            }
            return packet;
        }
    }
    
    static void free_flexible_packet(FlexibleDataPacket* packet) {
        if (!packet) return;
        
        size_t total_size = FlexibleDataPacket::calculate_size(packet->data_length);
        
        if (total_size <= POOL_ALLOC_MAX_BYTES) {
            // 释放到内存池
            memfree(packet);
        } else {
            // 释放到系统
            std::free(packet);
        }
    }
};

// 混合分配策略的环形队列
template<size_t Capacity>
class HybridRingBuffer {
private:
    struct PacketWrapper {
        FlexibleDataPacket* packet;
        bool is_pool_allocated;
        
        PacketWrapper() : packet(nullptr), is_pool_allocated(false) {}
        PacketWrapper(FlexibleDataPacket* p, bool pool) : packet(p), is_pool_allocated(pool) {}
    };
    
    PacketWrapper buffer_[Capacity];
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
    std::atomic<size_t> size_{0};
    mutable std::mutex mutex_;
    std::condition_variable not_full_;
    std::condition_variable not_empty_;
    
    // 统计信息
    std::atomic<uint64_t> pool_allocations_{0};
    std::atomic<uint64_t> system_allocations_{0};
    
public:
    HybridRingBuffer() {
        for (size_t i = 0; i < Capacity; ++i) {
            buffer_[i] = PacketWrapper();
        }
    }
    
    ~HybridRingBuffer() {
        clear();
    }
    
    // 智能分配数据包
    FlexibleDataPacket* allocate_packet(uint32_t data_length) {
        size_t total_size = FlexibleDataPacket::calculate_size(data_length);
        bool use_pool = total_size <= POOL_ALLOC_MAX_BYTES;
        
        FlexibleDataPacket* packet;
        
        if (use_pool) {
            // 使用内存池，但分配固定大小以保持池的一致性
            packet = static_cast<FlexibleDataPacket*>(memalloc(POOL_ALLOC_MAX_BYTES));
            pool_allocations_.fetch_add(1);
        } else {
            // 使用系统分配器
            packet = static_cast<FlexibleDataPacket*>(std::malloc(total_size));
            system_allocations_.fetch_add(1);
        }
        
        if (packet) {
            packet->timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now().time_since_epoch()).count();
            packet->sequence_id = 0;
            packet->data_type = 1;
            packet->data_length = data_length;
            packet->checksum = 0;
        }
        
        return packet;
    }
    
    // 智能释放数据包
    void deallocate_packet(FlexibleDataPacket* packet) {
        if (!packet) return;
        
        size_t total_size = FlexibleDataPacket::calculate_size(packet->data_length);
        
        if (total_size <= POOL_ALLOC_MAX_BYTES) {
            memfree(packet);
        } else {
            std::free(packet);
        }
    }
    
    bool try_push(FlexibleDataPacket* packet) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (size_.load() >= Capacity) {
            return false;
        }
        
        size_t current_tail = tail_.load();
        size_t total_size = FlexibleDataPacket::calculate_size(packet->data_length);
        bool is_pool = total_size <= POOL_ALLOC_MAX_BYTES;
        
        buffer_[current_tail] = PacketWrapper(packet, is_pool);
        tail_.store((current_tail + 1) % Capacity);
        size_.fetch_add(1);
        
        not_empty_.notify_one();
        return true;
    }
    
    FlexibleDataPacket* try_pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (size_.load() == 0) {
            return nullptr;
        }
        
        size_t current_head = head_.load();
        PacketWrapper wrapper = buffer_[current_head];
        buffer_[current_head] = PacketWrapper();
        head_.store((current_head + 1) % Capacity);
        size_.fetch_sub(1);
        
        not_full_.notify_one();
        return wrapper.packet;
    }
    
    void clear() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        while (size_.load() > 0) {
            size_t current_head = head_.load();
            if (buffer_[current_head].packet) {
                deallocate_packet(buffer_[current_head].packet);
                buffer_[current_head] = PacketWrapper();
            }
            head_.store((current_head + 1) % Capacity);
            size_.fetch_sub(1);
        }
    }
    
    void print_allocation_stats() {
        std::cout << "\n=== 分配策略统计 ===\n";
        std::cout << "- 内存池分配: " << pool_allocations_.load() << "\n";
        std::cout << "- 系统分配: " << system_allocations_.load() << "\n";
        uint64_t total = pool_allocations_.load() + system_allocations_.load();
        if (total > 0) {
            std::cout << "- 池分配比例: " << (100.0 * pool_allocations_.load() / total) << "%\n";
            std::cout << "- 系统分配比例: " << (100.0 * system_allocations_.load() / total) << "%\n";
        }
    }
};

// 柔性数组数据采集器
class FlexibleDataCollector {
private:
    static constexpr size_t BUFFER_SIZE = 512;
    
    HybridRingBuffer<BUFFER_SIZE> ring_buffer_;
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> sequence_counter_{0};
    std::thread producer_thread_;
    std::thread consumer_thread_;
    
    // 统计信息
    std::atomic<uint64_t> total_produced_{0};
    std::atomic<uint64_t> total_consumed_{0};
    std::atomic<uint64_t> dropped_packets_{0};
    
    // 数据长度分布（模拟不同大小的数据包）
    std::vector<uint32_t> data_size_distribution_ = {32, 64, 96, 128, 256, 512, 1024};
    
public:
    void start() {
        if (running_.load()) return;
        
        running_.store(true);
        producer_thread_ = std::thread(&FlexibleDataCollector::producer_loop, this);
        consumer_thread_ = std::thread(&FlexibleDataCollector::consumer_loop, this);
        
        std::cout << "柔性数组数据采集器已启动\n";
        std::cout << "- 支持数据长度范围: 0-1024 字节\n";
        std::cout << "- 池分配器阈值: " << (POOL_ALLOC_MAX_BYTES - FlexibleDataPacket::base_size()) << " 字节\n";
    }
    
    void stop() {
        if (!running_.load()) return;
        
        running_.store(false);
        
        if (producer_thread_.joinable()) {
            producer_thread_.join();
        }
        if (consumer_thread_.joinable()) {
            consumer_thread_.join();
        }
        
        ring_buffer_.clear();
        std::cout << "柔性数组数据采集器已停止\n";
    }
    
    void print_statistics() {
        std::cout << "\n=== 柔性数组采集统计 ===\n";
        std::cout << "- 生产数据包: " << total_produced_.load() << "\n";
        std::cout << "- 消费数据包: " << total_consumed_.load() << "\n";
        std::cout << "- 丢弃数据包: " << dropped_packets_.load() << "\n";
        
        ring_buffer_.print_allocation_stats();
        
        std::cout << "- 当前内存使用: " << (memory::get_usage() / 1024) << " KB\n";
        std::cout << "- 峰值内存使用: " << (memory::get_peak_usage() / 1024) << " KB\n";
    }
    
private:
    void producer_loop() {
        std::cout << "柔性数组生产者线程启动\n";
        
        while (running_.load()) {
            // 随机选择数据大小
            uint32_t data_size = data_size_distribution_[rand() % data_size_distribution_.size()];
            
            // 分配柔性数组数据包
            FlexibleDataPacket* packet = ring_buffer_.allocate_packet(data_size);
            
            if (packet) {
                packet->sequence_id = sequence_counter_.fetch_add(1);
                
                // 填充数据
                for (uint32_t i = 0; i < data_size; ++i) {
                    packet->data[i] = static_cast<uint8_t>(rand() % 256);
                }
                
                // 计算校验和
                packet->checksum = 0;
                for (uint32_t i = 0; i < data_size; ++i) {
                    packet->checksum += packet->data[i];
                }
                
                // 尝试入队
                if (ring_buffer_.try_push(packet)) {
                    total_produced_.fetch_add(1);
                } else {
                    // 队列满，丢弃数据包
                    ring_buffer_.deallocate_packet(packet);
                    dropped_packets_.fetch_add(1);
                }
            }
            
            // 模拟采集频率
            std::this_thread::sleep_for(std::chrono::microseconds(2000));
        }
        
        std::cout << "柔性数组生产者线程结束\n";
    }
    
    void consumer_loop() {
        std::cout << "柔性数组消费者线程启动\n";
        
        while (running_.load() || ring_buffer_.size() > 0) {
            FlexibleDataPacket* packet = ring_buffer_.try_pop();
            
            if (packet) {
                // 处理数据包
                process_packet(packet);
                
                // 释放内存
                ring_buffer_.deallocate_packet(packet);
                
                total_consumed_.fetch_add(1);
            } else {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }
        
        std::cout << "柔性数组消费者线程结束\n";
    }
    
    void process_packet(const FlexibleDataPacket* packet) {
        // 验证校验和
        uint32_t calculated_checksum = 0;
        for (uint32_t i = 0; i < packet->data_length; ++i) {
            calculated_checksum += packet->data[i];
        }
        
        if (calculated_checksum != packet->checksum) {
            std::cerr << "柔性数组数据包校验失败: seq=" << packet->sequence_id 
                      << ", size=" << packet->data_length << "\n";
        }
        
        // 模拟处理时间（根据数据大小调整）
        auto process_time = std::chrono::microseconds(500 + packet->data_length / 10);
        std::this_thread::sleep_for(process_time);
    }
};

int main() {
    std::cout << "柔性数组数据采集模块内存管理分析\n";
    std::cout << "================================\n";
    
    try {
        // 1. 分析内存分配策略
        FlexibleArrayAnalysis::analyze_memory_strategy();
        
        // 2. 性能对比测试
        FlexibleArrayAnalysis::performance_comparison();
        
        // 3. 实际柔性数组采集测试
        std::cout << "\n=== 柔性数组数据采集实战测试 ===\n";
        FlexibleDataCollector collector;
        
        collector.start();
        
        // 运行10秒
        std::this_thread::sleep_for(std::chrono::seconds(10));
        
        collector.print_statistics();
        collector.stop();
        
        std::cout << "\n=== 最终内存统计 ===\n";
        std::cout << "当前内存使用: " << (memory::get_usage() / 1024) << " KB\n";
        std::cout << "峰值内存使用: " << (memory::get_peak_usage() / 1024) << " KB\n";
        
    } catch (const std::exception& e) {
        std::cerr << "错误: " << e.what() << "\n";
        return 1;
    }
    
    return 0;
}

/*
柔性数组评估结论：

⚠️ 部分支持，需要混合分配策略

1. 关键限制：
   - 基础结构体：24字节
   - 池分配器限制：128字节
   - 池支持的最大数据长度：104字节
   - 超过104字节的数据需要系统分配器

2. 混合分配策略：
   - 小数据包（≤104字节）：使用内存池，高性能
   - 大数据包（>104字节）：使用系统分配器，性能较低
   - 需要在运行时根据数据大小选择分配策略

3. 性能影响：
   - 小数据包：保持高性能优势
   - 大数据包：性能下降，但仍可接受
   - 内存使用：根据实际数据大小分配，更节省内存

4. 实现复杂度：
   - 需要混合分配/释放逻辑
   - 环形队列需要记录分配策略
   - 统计和监控更复杂

5. 适用场景：
   - 数据大小变化较大的采集系统
   - 需要节省内存的场景
   - 可以接受部分性能损失的应用

推荐：
- 如果数据大小相对固定且≤104字节：使用固定大小结构体
- 如果数据大小变化很大：使用柔性数组 + 混合分配策略
- 如果性能是第一优先级：避免柔性数组
*/