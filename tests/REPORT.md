# 阶段 1 测试记录

[返回项目入口](../README.md)

验证日期：2026-11-30。范围：非阻塞监听、epoll LT、接入后关闭、启动错误与资源回收。尚未实现数据转发。

## 环境

| 项目 | 实际环境 |
|---|---|
| 系统 | Ubuntu 24.04.1 LTS，WSL1 |
| 内核标识 | Linux 4.4.0-19041-Microsoft |
| 编译器 | G++ 13.3.0 |
| 构建工具 | CMake 3.28.3，Make |
| 测试脚本 | Python 3.12.3 |
| 构建方式 | Debug，C++17，-Wall -Wextra -Wpedantic |

## 复现命令

在 Linux 项目根目录执行：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
python3 tests/stage1_smoke.py
```

确保没有手动启动的实例占用 8000 端口。脚本只结束自己创建的进程。

## 结果

| 检查 | 结果 |
|---|---|
| CMake 配置、G++ 编译 | 通过，未产生编译警告 |
| 启动并监听 127.0.0.1:8000 | 通过 |
| 接入客户端后立即关闭，客户端读到 EOF | 通过 |
| 4 批、每批 16 个并发连接 | 通过，共 64 次 |
| 连接结束后的描述符数量 | 通过，保持 5 个 |
| 空闲 0.5 秒的 CPU 时间 | 通过，增加 0 ticks |
| 结束后重新启动并监听相同地址 | 通过 |
| 同地址第二个实例应绑定失败 | SKIP，当前 WSL1 的地址复用行为与目标验收不符 |

以上为阶段 1 功能检查，不是代理吞吐量或延迟性能结论。

## WSL1 端口复用差异

在本机使用独立 Python Socket 程序复现：两个 Socket 都设置 SO_REUSEADDR 后，能够依次在相同地址 bind、listen；未设置时，第二个返回 Address already in use。

因此第二个代理实例在本机可能继续运行，原端口冲突测试等待失败退出时超时。应用仍保留 SO_REUSEADDR 和 bind 返回值检查。

测试脚本仅在内核标识为 WSL1 且独立双 Socket 探测复现该行为时，将冲突项标记 SKIP。其他环境严格检查第二个实例非零退出，并包含 bind 错误。

待办：在标准 Linux 或 WSL2 上重新运行完整脚本，补齐端口冲突验收。尚未转换本机 WSL 发行版。
