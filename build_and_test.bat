@echo off
echo 池分配器集成构建和测试脚本
echo ==============================

:: 检查编译器
where cl >nul 2>nul
if %errorlevel% neq 0 (
    echo 错误: 未找到 MSVC 编译器 (cl.exe)
    echo 请运行 "Developer Command Prompt for Visual Studio"
    pause
    exit /b 1
)

echo 正在编译池分配器实现...
cl /c /EHsc /std:c++14 portable_pool_allocator.cc
if %errorlevel% neq 0 (
    echo 编译 portable_pool_allocator.cc 失败
    pause
    exit /b 1
)

echo 正在编译集成测试...
cl /EHsc /std:c++14 /I. pool_integration_example.cpp portable_pool_allocator.obj
if %errorlevel% neq 0 (
    echo 编译 pool_integration_example.cpp 失败
    pause
    exit /b 1
)

echo 正在编译内存跟踪测试...
cl /EHsc /std:c++14 /I. memory_tracking_test.cpp portable_pool_allocator.obj
if %errorlevel% neq 0 (
    echo 编译 memory_tracking_test.cpp 失败
    pause
    exit /b 1
)

echo 编译成功！正在运行测试...
echo ==============================
echo 运行池分配器集成测试:
pool_integration_example.exe

echo.
echo ==============================
echo 运行内存跟踪测试:
memory_tracking_test.exe

echo ==============================
echo 所有测试完成！

pause
