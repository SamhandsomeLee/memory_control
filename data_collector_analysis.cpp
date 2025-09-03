// 数据采集模块内存管理分析和实现方案
// 评估当前内存管理器对128字节数据采集的支持能力

#include "memory.h"
#include "memory_interface.h"
#include "portable_pool_allocator.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <atomic>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>

// 数据采集结构体 - 128字节
struct DataPacket {
    uint64_t timestamp;        // 8字节 - 时间戳
    uint32_t sequence_id;      // 4字节 - 序列号
    uint32_t data_type;        // 4字节 - 数据类型
    uint32_t data_length;      // 4字节 - 数据长度
    uint32_t checksum;         // 4字节 - 校验和
    uint8_t  data[104];        // 104字节 - 实际数据
    
    DataPacket() : timestamp(0), sequence_id(0), data_type(0), 
                   data_length(0), checksum(0) {
        memset(data, 0, sizeof(data));
    }
    
    // 验证数据包大小
    static_assert(sizeof(DataPacket) == 128, "DataPacket must be exactly 128 bytes");
};

// 内存池配置分析
class MemoryPoolAnalysis {
public:
    static void analyze_pool_suitability() {
        std::cout << "=== 内存池适用性分析 ===\n";
        
        // 1. 池分配器配置检查
        std::cout << "池分配器配置:\n";
        std::cout << "- 最大池化大小: " << POOL_ALLOC_MAX_BYTES << " 字节\n";
        std::cout << "- 对齐大小: 8 字节\n";
        std::cout << "- 数据包大小: " << sizeof(DataPacket) << " 字节\n";
        
        // 2. 适用性判断
        if (sizeof(DataPacket) <= POOL_ALLOC_MAX_BYTES) {
            std::cout << "✓ 数据包大小完全适合池分配器\n";
            std::cout << "✓ 将享受池分配器的高性能优势\n";
        } else {
            std::cout << "✗ 数据包大小超出池分配器范围\n";
            std::cout << "✗ 将使用系统分配器（性能较低）\n";
        }
        
        // 3. 内存对齐检查
        std::cout << "\n内存对齐分析:\n";
        std::cout << "- DataPacket对齐: " << alignof(DataPacket) << " 字节\n";
        std::cout << "- 池分配器对齐: 8 字节\n";
        std::cout << "- 对齐兼容性: " << (alignof(DataPacket) <= 8 ? "✓ 兼容" : "✗ 不兼容") << "\n";
    }
    
    static void performance_test() {
        std::cout << "\n=== 性能测试 ===\n";
        
        const int test_count = 10000;
        std::vector<DataPacket*> packets;
        
        // 分配性能测试
        auto start = std::chrono::high_resolution_clock::now();
        
        for (int i = 0; i < test_count; ++i) {
            DataPacket* packet = memnew(DataPacket);
            packet->sequence_id = i;
            packet->timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now().time_since_epoch()).count();
            packets.push_back(packet);
        }
        
        auto alloc_end = std::chrono::high_resolution_clock::now();
        
        // 释放性能测试
        for (DataPacket* packet : packets) {
            memdelete(packet);
        }
        
        auto free_end = std::chrono::high_resolution_clock::now();
        
        // 计算性能指标
        auto alloc_time = std::chrono::duration_cast<std::chrono::microseconds>(alloc_end - start);
        auto free_time = std::chrono::duration_cast<std::chrono::microseconds>(free_end - alloc_end);
        
        std::cout << "分配 " << test_count << " 个数据包:\n";
        std::cout << "- 分配耗时: " << alloc_time.count() << " 微秒\n";
        std::cout << "- 平均分配: " << (double)alloc_time.count() / test_count << " 微秒/包\n";
        std::cout << "- 释放耗时: " << free_time.count() << " 微秒\n";
        std::cout << "- 平均释放: " << (double)free_time.count() / test_count << " 微秒/包\n";
        std::cout << "- 总吞吐量: " << (test_count * 1000000.0) / (alloc_time.count() + free_time.count()) << " 包/秒\n";
    }
};

// 环形队列实现（基于内存池）
template<typename T, size_t Capacity>
class RingBuffer {
private:
    T* buffer_[Capacity];
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
    std::atomic<size_t> size_{0};
    mutable std::mutex mutex_;
    std::condition_variable not_full_;
    std::condition_variable not_empty_;
    
public:
    RingBuffer() {
        // 预分配所有缓冲区槽位
        for (size_t i = 0; i < Capacity; ++i) {
            buffer_[i] = nullptr;
        }
    }
    
    ~RingBuffer() {
        clear();
    }
    
    // 非阻塞入队
    bool try_push(T* item) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (size_.load() >= Capacity) {
            return false; // 队列满
        }
        
        size_t current_tail = tail_.load();
        buffer_[current_tail] = item;
        tail_.store((current_tail + 1) % Capacity);
        size_.fetch_add(1);
        
        not_empty_.notify_one();
        return true;
    }
    
    // 阻塞入队
    void push(T* item) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        not_full_.wait(lock, [this] { return size_.load() < Capacity; });
        
        size_t current_tail = tail_.load();
        buffer_[current_tail] = item;
        tail_.store((current_tail + 1) % Capacity);
        size_.fetch_add(1);
        
        not_empty_.notify_one();
    }
    
    // 非阻塞出队
    T* try_pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (size_.load() == 0) {
            return nullptr; // 队列空
        }
        
        size_t current_head = head_.load();
        T* item = buffer_[current_head];
        buffer_[current_head] = nullptr;
        head_.store((current_head + 1) % Capacity);
        size_.fetch_sub(1);
        
        not_full_.notify_one();
        return item;
    }
    
    // 阻塞出队
    T* pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        not_empty_.wait(lock, [this] { return size_.load() > 0; });
        
        size_t current_head = head_.load();
        T* item = buffer_[current_head];
        buffer_[current_head] = nullptr;
        head_.store((current_head + 1) % Capacity);
        size_.fetch_sub(1);
        
        not_full_.notify_one();
        return item;
    }
    
    size_t size() const {
        return size_.load();
    }
    
    bool empty() const {
        return size_.load() == 0;
    }
    
    bool full() const {
        return size_.load() >= Capacity;
    }
    
    void clear() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        while (size_.load() > 0) {
            size_t current_head = head_.load();
            if (buffer_[current_head]) {
                memdelete(buffer_[current_head]);
                buffer_[current_head] = nullptr;
            }
            head_.store((current_head + 1) % Capacity);
            size_.fetch_sub(1);
        }
    }
};

// 数据采集器实现
class DataCollector {
private:
    static constexpr size_t BUFFER_SIZE = 1024; // 环形队列大小
    
    RingBuffer<DataPacket, BUFFER_SIZE> ring_buffer_;
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> sequence_counter_{0};
    std::thread producer_thread_;
    std::thread consumer_thread_;
    
    // 统计信息
    std::atomic<uint64_t> total_produced_{0};
    std::atomic<uint64_t> total_consumed_{0};
    std::atomic<uint64_t> dropped_packets_{0};
    
public:
    DataCollector() = default;
    
    ~DataCollector() {
        stop();
    }
    
    void start() {
        if (running_.load()) {
            return;
        }
        
        running_.store(true);
        producer_thread_ = std::thread(&DataCollector::producer_loop, this);
        consumer_thread_ = std::thread(&DataCollector::consumer_loop, this);
        
        std::cout << "数据采集器已启动\n";
        std::cout << "- 环形队列大小: " << BUFFER_SIZE << "\n";
        std::cout << "- 数据包大小: " << sizeof(DataPacket) << " 字节\n";
        std::cout << "- 总缓冲区大小: " << (BUFFER_SIZE * sizeof(DataPacket) / 1024) << " KB\n";
    }
    
    void stop() {
        if (!running_.load()) {
            return;
        }
        
        running_.store(false);
        
        if (producer_thread_.joinable()) {
            producer_thread_.join();
        }
        
        if (consumer_thread_.joinable()) {
            consumer_thread_.join();
        }
        
        // 清理剩余数据
        ring_buffer_.clear();
        
        std::cout << "数据采集器已停止\n";
    }
    
    void print_statistics() {
        std::cout << "\n=== 采集统计 ===\n";
        std::cout << "- 生产数据包: " << total_produced_.load() << "\n";
        std::cout << "- 消费数据包: " << total_consumed_.load() << "\n";
        std::cout << "- 丢弃数据包: " << dropped_packets_.load() << "\n";
        std::cout << "- 队列当前大小: " << ring_buffer_.size() << "\n";
        std::cout << "- 内存使用: " << (memory::get_usage() / 1024) << " KB\n";
        std::cout << "- 峰值内存: " << (memory::get_peak_usage() / 1024) << " KB\n";
    }
    
private:
    void producer_loop() {
        std::cout << "生产者线程启动\n";
        
        while (running_.load()) {
            // 创建新数据包（使用内存池）
            DataPacket* packet = memnew(DataPacket);
            
            // 填充数据
            packet->timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now().time_since_epoch()).count();
            packet->sequence_id = sequence_counter_.fetch_add(1);
            packet->data_type = 1; // 示例数据类型
            packet->data_length = sizeof(packet->data);
            
            // 模拟数据采集
            for (size_t i = 0; i < sizeof(packet->data); ++i) {
                packet->data[i] = static_cast<uint8_t>(rand() % 256);
            }
            
            // 计算简单校验和
            packet->checksum = 0;
            for (size_t i = 0; i < sizeof(packet->data); ++i) {
                packet->checksum += packet->data[i];
            }
            
            // 尝试入队
            if (ring_buffer_.try_push(packet)) {
                total_produced_.fetch_add(1);
            } else {
                // 队列满，丢弃数据包
                memdelete(packet);
                dropped_packets_.fetch_add(1);
            }
            
            // 模拟采集频率（1000 Hz）
            std::this_thread::sleep_for(std::chrono::microseconds(1000));
        }
        
        std::cout << "生产者线程结束\n";
    }
    
    void consumer_loop() {
        std::cout << "消费者线程启动\n";
        
        while (running_.load() || !ring_buffer_.empty()) {
            DataPacket* packet = ring_buffer_.try_pop();
            
            if (packet) {
                // 处理数据包
                process_packet(packet);
                
                // 释放内存（回到内存池）
                memdelete(packet);
                
                total_consumed_.fetch_add(1);
            } else {
                // 队列空，短暂休眠
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }
        
        std::cout << "消费者线程结束\n";
    }
    
    void process_packet(const DataPacket* packet) {
        // 模拟数据处理
        // 在实际应用中，这里会进行数据解析、存储、转发等操作
        
        // 验证校验和
        uint32_t calculated_checksum = 0;
        for (size_t i = 0; i < sizeof(packet->data); ++i) {
            calculated_checksum += packet->data[i];
        }
        
        if (calculated_checksum != packet->checksum) {
            std::cerr << "数据包校验失败: seq=" << packet->sequence_id << "\n";
        }
        
        // 模拟处理时间
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
};

// 压力测试
class StressTest {
public:
    static void run_memory_stress_test() {
        std::cout << "\n=== 内存压力测试 ===\n";
        
        const int iterations = 100000;
        const int concurrent_packets = 1000;
        
        std::cout << "测试参数:\n";
        std::cout << "- 迭代次数: " << iterations << "\n";
        std::cout << "- 并发数据包: " << concurrent_packets << "\n";
        std::cout << "- 总内存需求: " << (concurrent_packets * sizeof(DataPacket) / 1024) << " KB\n";
        
        auto start_time = std::chrono::high_resolution_clock::now();
        
        for (int iter = 0; iter < iterations; ++iter) {
            std::vector<DataPacket*> packets;
            
            // 批量分配
            for (int i = 0; i < concurrent_packets; ++i) {
                DataPacket* packet = memnew(DataPacket);
                packet->sequence_id = iter * concurrent_packets + i;
                packets.push_back(packet);
            }
            
            // 批量释放
            for (DataPacket* packet : packets) {
                memdelete(packet);
            }
            
            // 每1000次迭代输出进度
            if (iter % 1000 == 0) {
                std::cout << "进度: " << iter << "/" << iterations 
                          << " (内存使用: " << (memory::get_usage() / 1024) << " KB)\n";
            }
        }
        
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
        
        std::cout << "\n压力测试结果:\n";
        std::cout << "- 总耗时: " << duration.count() << " 毫秒\n";
        std::cout << "- 总操作数: " << (iterations * concurrent_packets * 2) << " (分配+释放)\n";
        std::cout << "- 平均操作速度: " << ((iterations * concurrent_packets * 2 * 1000.0) / duration.count()) << " 操作/秒\n";
        std::cout << "- 峰值内存使用: " << (memory::get_peak_usage() / 1024) << " KB\n";
        std::cout << "- 当前内存使用: " << (memory::get_usage() / 1024) << " KB\n";
    }
};

int main() {
    std::cout << "数据采集模块内存管理分析\n";
    std::cout << "========================\n";
    
    try {
        // 1. 分析内存池适用性
        MemoryPoolAnalysis::analyze_pool_suitability();
        
        // 2. 性能测试
        MemoryPoolAnalysis::performance_test();
        
        // 3. 压力测试
        StressTest::run_memory_stress_test();
        
        // 4. 实际数据采集测试
        std::cout << "\n=== 数据采集实战测试 ===\n";
        DataCollector collector;
        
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
评估结论：

✅ 完全支持数据采集需求

1. 内存池适配性：
   - 数据包大小128字节 ≤ 池分配器最大128字节 ✓
   - 完美匹配池分配器的设计目标
   - 享受池分配器的所有性能优势

2. 性能优势：
   - 小对象分配速度极快（微秒级）
   - 内存碎片最小化
   - 线程安全的高并发支持
   - 预分配机制减少系统调用

3. 实际应用场景：
   - 高频数据采集（1000+ Hz）
   - 实时数据处理
   - 内存池 + 环形队列的经典组合
   - 生产者-消费者模式完美支持

4. 扩展能力：
   - 支持多生产者多消费者
   - 可配置的队列大小
   - 完整的统计和监控
   - 优雅的启动和停止机制

推荐配置：
- 使用 EmbeddedConfig 或 ThreadSafeConfig
- 环形队列大小根据采集频率调整
- 启用内存统计监控队列健康状态
*/