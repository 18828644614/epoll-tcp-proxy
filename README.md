# 基于 epoll 的事件驱动 TCP 代理与负载均衡服务器

项目目标：使用 C++17、Linux Socket 和 epoll，完成可靠双向转发，再逐步加入背压、半关闭、超时回收和连接级负载均衡。

> 当前状态：已完成阶段 2。代理监听 `127.0.0.1:8000`，为每个客户端非阻塞连接固定后端 `127.0.0.1:9001`，以 epoll LT 双向转发数据。断开时暂时关闭整条会话，尚不支持半关闭后排空。

## 构建和启动

在 Linux 环境的项目根目录执行，需要 G++、CMake 和 Make：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
./build/epoll_tcp_proxy
```

Windows 用户先进入 WSL，再切换到项目目录：

```bash
cd /mnt/e/MarkDown/epoll-tcp-proxy
```

启动后输出：

```text
[listen] 127.0.0.1:8000 (epoll LT, upstream 127.0.0.1:9001)
```

## 阶段 2 验证

停止手动启动的代理和后端，确保 8000、9001 端口空闲。在 Linux 项目根目录执行：

```bash
ctest --test-dir build --output-on-failure
python3 tests/stage2_relay_smoke.py
```

脚本使用 Python 3.9+，自行启动代理和临时 Echo 后端。它验证随机二进制分段传输、并发会话回包隔离、空闲连接不忙循环，以及后端拒绝连接后的恢复和 fd 回收。

## VS Code 跳转到定义

在 VS Code 中打开项目根目录并启用 Microsoft **C/C++** 扩展（`ms-vscode.cpptools`）。打开 `src/main.cpp`，在 `server.run()` 的 `run` 上按 `Ctrl+左键` 或 `F12`，即可跳到 `src/proxy_server.cpp` 中的 `ProxyServer::run()`。如果项目启动时已经打开，可以执行 `Developer: Reload Window` 重新加载配置。

要索引 `<sys/epoll.h>` 等 Linux 系统头文件，在 Windows 的 VS Code 中启用 WSL 扩展并执行 `WSL: Reopen Folder in WSL`，再为 WSL 安装 C/C++ 扩展。然后在 Linux 终端的项目根目录执行以下命令，生成 `build/compile_commands.json`。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
```

## 早期阶段验证记录

`tests/stage1_smoke.py` 针对阶段 1 的“接入即关闭”版本，请勿用于当前程序。历史结果与 WSL1 端口冲突限制见 [测试记录](tests/REPORT.md)。

`tests/stage2_connect_smoke.py` 针对阶段 2.2 的“只建连、不转发”版本；当前版本使用转发测试。

## 阅读顺序

1. [项目大纲](docs/01-项目大纲.md)：目标、功能范围和验收要求。
2. [项目框架](docs/02-项目框架.md)：当前结构，以及阶段 2 的扩展方式。
3. [实现步骤](docs/03-实现步骤.md)：按阶段编码与验收。

## 当前代码框架

```text
main
  └── ProxyServer
        ├── init_listener：创建、设置、绑定并监听 Socket
        ├── init_epoll：创建 epoll，注册监听 Socket
        ├── event_loop：按端点 ID 分发事件
        ├── start_session：创建会话并非阻塞连接后端
        ├── handle_endpoint_event：确认连接结果并推进双向读写
        ├── update_interests：根据两方向缓冲区更新端点订阅
        └── close_session：注销端点、关闭两端并移除会话
```

构造函数保存监听地址，run 初始化并进入事件循环，析构函数清理初始化失败或运行返回后持有的资源。阶段 1 未注册自定义退出信号处理，Ctrl+C 由默认信号行为终止进程并由系统回收描述符；优雅退出在阶段 6 完善。

## 主要目录

```text
epoll-tcp-proxy/
├── CMakeLists.txt
├── README.md
├── src/
│   ├── main.cpp
│   ├── proxy_server.h
│   ├── proxy_server.cpp
│   ├── session.h / session.cpp
│   └── buffer.h / buffer.cpp
├── docs/
│   ├── 01-项目大纲.md
│   ├── 02-项目框架.md
│   └── 03-实现步骤.md
├── tests/
│   ├── stage1_smoke.py
│   ├── buffer_test.cpp
│   ├── stage2_connect_smoke.py
│   ├── stage2_relay_smoke.py
│   └── REPORT.md
├── config/                  # 预留：后续配置示例
└── .gitignore
```

## 后续框架

保持一个线程、一个 epoll，阶段 2 引入 Session 和 Buffer：

```text
ProxyServer：事件循环、会话管理、后端选择、超时、统计
  └── Session：一组连接、双向转发、背压、半关闭
        └── Buffer × 2：两个方向的待发送数据
```

阶段 2 的目标：将数据转发到固定 Echo 后端 `127.0.0.1:9001`，多个客户端都能收到内容完全一致的响应。

## 进度

- [x] 建立项目目录、项目大纲、模块框架和实现步骤。
- [x] 阶段 1：最小工程代码与环境内验证，端口冲突验收待标准 Linux / WSL2 复核。
- [x] 阶段 2：完成单后端、LT 模式双向转发。
- [ ] 阶段 3：完成半关闭、异常处理和资源回收。
- [ ] 阶段 4：加入背压、容量限制和超时。
- [ ] 阶段 5：加入轮询、最少连接数和运行统计。
- [ ] 阶段 6：完成配置、测试脚本、性能报告和简历材料。
- [ ] 选做：ET、被动故障检测、进一步性能优化。
