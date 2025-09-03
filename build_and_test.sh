#!/bin/bash

echo "池分配器集成构建和测试脚本"
echo "=============================="

# 检查编译器
if ! command -v g++ &> /dev/null; then
    echo "错误: 未找到 g++ 编译器"
    echo "请安装 g++ (sudo apt install g++ 或类似命令)"
    exit 1
fi

echo "正在编译池分配器实现..."
g++ -c -std=c++14 -O2 portable_pool_allocator.cc
if [ $? -ne 0 ]; then
    echo "编译 portable_pool_allocator.cc 失败"
    exit 1
fi

echo "正在编译集成测试..."
g++ -std=c++14 -O2 -I. -o pool_integration_example pool_integration_example.cpp portable_pool_allocator.o
if [ $? -ne 0 ]; then
    echo "编译 pool_integration_example.cpp 失败"
    exit 1
fi

echo "正在编译内存跟踪测试..."
g++ -std=c++14 -O2 -I. -o memory_tracking_test memory_tracking_test.cpp portable_pool_allocator.o
if [ $? -ne 0 ]; then
    echo "编译 memory_tracking_test.cpp 失败"
    exit 1
fi

echo "编译成功！正在运行测试..."
echo "=============================="
echo "运行池分配器集成测试:"
./pool_integration_example

echo ""
echo "=============================="
echo "运行内存跟踪测试:"
./memory_tracking_test

echo "=============================="
echo "所有测试完成！"
