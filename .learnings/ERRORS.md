# 错误记录（Errors）

## [ERR-20261130-001] WSL1_SO_REUSEADDR

**Logged**: 2026-11-30
**Priority**: medium
**Status**: pending
**Area**: tests

### 摘要（Summary）
阶段 1 端口冲突用例在本机 WSL1 上超时；独立 Socket 探测确认，双方设置 SO_REUSEADDR 后可以在同地址重复监听。

### 原始错误（Error）

```text
subprocess.TimeoutExpired: Command '['/mnt/e/MarkDown/epoll-tcp-proxy/build/epoll_tcp_proxy']' timed out after 5 seconds
```

### 上下文（Context）
Ubuntu 24.04.1 / WSL1，内核 4.4.0-19041-Microsoft。第一个代理仍在监听，第二个代理未返回预期的 bind 错误。

### 建议修复（Suggested Fix）
保留标准 Linux 实现与错误检查。测试仅在 WSL1 且独立探测复现异常时明确标记 SKIP；在标准 Linux 或 WSL2 上补充验收。其他功能检查已通过。

### 元数据（Metadata）
- Reproducible: yes
- Related Files: tests/stage1_smoke.py, tests/REPORT.md, src/proxy_server.cpp

## [ERR-20261130-002] apply_patch

**Logged**: 2026-11-30T15:12:19+08:00
**Priority**: low
**Status**: resolved
**Area**: config

### 摘要（Summary）
当前 Windows 的 `apply_patch.bat` 需要位置参数，通过 PowerShell 管道传入补丁未生效。

### 原始错误（Error）

```text
Error: --codex-run-as-apply-patch requires a UTF-8 PATCH argument.
```

### 建议修复（Suggested Fix）
检查补丁包装脚本的参数约定，或用 PowerShell 原生文件 API 按锚点做局部修改并检查差异。

### 元数据（Metadata）
- Reproducible: yes

### 解决情况（Resolution）
- **Resolved**: 2026-11-30T15:12:19+08:00
- **Notes**: 已使用 PowerShell 文件 API 写入并验证项目配置。
