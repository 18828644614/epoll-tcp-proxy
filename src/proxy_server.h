#pragma once

#include "session.h"

#include <cstdint>
#include <string>
#include <unordered_map>

class ProxyServer {
public:
    ProxyServer(std::string listen_ip, std::uint16_t listen_port);
    ~ProxyServer();

    ProxyServer(const ProxyServer&) = delete;
    ProxyServer& operator=(const ProxyServer&) = delete;

    // 初始化并运行事件循环；失败返回非零值。
    int run();

private:
    enum class EndpointRole { Client, Upstream };

    struct Registration {
        std::uint64_t session_id;
        EndpointRole role;
    };

    bool init_listener();
    bool init_epoll();
    int event_loop();
    bool accept_clients();
    void start_session(int client_fd);
    bool register_endpoint(Session& session, EndpointRole role, std::uint32_t events);
    bool set_endpoint_events(int operation, Endpoint& endpoint, std::uint32_t events);
    bool update_interests(Session& session);
    void handle_endpoint_event(std::uint64_t endpoint_id, std::uint32_t events);
    bool on_upstream_connected(Session& session);
    void close_session(std::uint64_t session_id, const char* reason) noexcept;
    void close_resources() noexcept;

    std::string listen_ip_;
    std::uint16_t listen_port_;
    int listen_fd_ = -1;
    int epoll_fd_ = -1;
    std::uint64_t next_session_id_ = 1;
    std::uint64_t next_endpoint_id_ = 1;
    std::unordered_map<std::uint64_t, Session> sessions_;
    std::unordered_map<std::uint64_t, Registration> registrations_;
};
