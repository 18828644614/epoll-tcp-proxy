#pragma once

#include <cstdint>
#include <string>

class ProxyServer {
public:
    ProxyServer(std::string listen_ip, std::uint16_t listen_port);
    ~ProxyServer();

    ProxyServer(const ProxyServer&) = delete;
    ProxyServer& operator=(const ProxyServer&) = delete;

    // 初始化并运行事件循环；失败返回非零值。
    int run();

private:
    bool init_listener();
    bool init_epoll();
    int event_loop();
    bool accept_clients();
    void close_resources() noexcept;

    std::string listen_ip_;
    std::uint16_t listen_port_;
    int listen_fd_ = -1;
    int epoll_fd_ = -1;
};
