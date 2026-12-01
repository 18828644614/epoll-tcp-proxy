#include "proxy_server.h"

#include <arpa/inet.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <utility>

namespace {

constexpr std::uint64_t listener_id = 0;
constexpr std::uint16_t upstream_port = 9001;
constexpr std::size_t buffer_limit = 64 * 1024;
constexpr std::uint32_t closed_events = EPOLLERR | EPOLLHUP | EPOLLRDHUP;

void log_system_error(const char* operation, int error = errno) {
    std::cerr << "[error] " << operation << ": " << std::strerror(error)
              << " (errno=" << error << ")\n";
}

}  // namespace

ProxyServer::ProxyServer(std::string listen_ip, std::uint16_t listen_port)
    : listen_ip_(std::move(listen_ip)), listen_port_(listen_port) {}

ProxyServer::~ProxyServer() {
    close_resources();
}

int ProxyServer::run() {
    if (!init_listener() || !init_epoll()) {
        return EXIT_FAILURE;
    }

    std::cout << "[listen] " << listen_ip_ << ':' << listen_port_
              << " (epoll LT, upstream 127.0.0.1:" << upstream_port << ')' << std::endl;
    return event_loop();
}

bool ProxyServer::init_listener() {
    // AF_INET 选择 IPv4, SOCK_NONBLOCK 让监听 socket 使用非阻塞模式, 
    // SOCK_CLOEXEC 设置 close-on-exec。如果进程之后成功用 execve() 加载另一个程序，这个 fd 会自动关闭
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listen_fd_ == -1) {
        log_system_error("socket");
        return false;
    }

    const int reuse_address = 1;
    // SOL_SOCKET 指定 socket 层，SO_REUSEADDR 放宽本地地址的重用规则
    if (::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR,
                     &reuse_address, sizeof(reuse_address)) == -1) {
        log_system_error("setsockopt(SO_REUSEADDR)");
        return false;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(listen_port_);
    const int result = ::inet_pton(AF_INET, listen_ip_.c_str(), &address.sin_addr);
    if (result != 1) {
        if (result == -1) {
            log_system_error("inet_pton");
        } else {
            std::cerr << "[error] Invalid IPv4 address: " << listen_ip_ << '\n';
        }
        return false;
    }

    if (::bind(listen_fd_, reinterpret_cast<const sockaddr*>(&address),
               sizeof(address)) == -1) {
        log_system_error("bind");
        return false;
    }

    if (::listen(listen_fd_, SOMAXCONN) == -1) {
        log_system_error("listen");
        return false;
    }
    return true;
}

bool ProxyServer::init_epoll() {
    epoll_fd_ = ::epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd_ == -1) {
        log_system_error("epoll_create1");
        return false;
    }

    epoll_event event{};
    event.events = EPOLLIN;
    event.data.u64 = listener_id;
    if (::epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, listen_fd_, &event) == -1) {
        log_system_error("epoll_ctl(ADD listener)");
        return false;
    }
    return true;
}

int ProxyServer::event_loop() {
    constexpr int max_events = 16;
    epoll_event events[max_events]{};

    while (true) {
        const int count = ::epoll_wait(epoll_fd_, events, max_events, -1);
        if (count == -1) {
            if (errno == EINTR) {
                continue;
            }
            log_system_error("epoll_wait");
            return EXIT_FAILURE;
        }

        for (int i = 0; i < count; ++i) {
            const auto endpoint_id = events[i].data.u64;
            const auto flags = events[i].events;
            if (endpoint_id != listener_id) {
                handle_endpoint_event(endpoint_id, flags);
                continue;
            }
            if ((flags & (EPOLLERR | EPOLLHUP)) != 0) {
                std::cerr << "[error] Listening socket reported an error or hangup\n";
                return EXIT_FAILURE;
            }
            if ((flags & EPOLLIN) != 0 && !accept_clients()) {
                return EXIT_FAILURE;
            }
        }
    }
}

bool ProxyServer::accept_clients() {
    while (true) {
        sockaddr_in client_address{};
        socklen_t address_length = sizeof(client_address);
        const int client_fd = ::accept4(
            listen_fd_, reinterpret_cast<sockaddr*>(&client_address),
            &address_length, SOCK_NONBLOCK | SOCK_CLOEXEC);

        if (client_fd == -1) {
            if (errno == EINTR || errno == ECONNABORTED) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return true;
            }
            log_system_error("accept4");
            return false;
        }

        char address_text[INET_ADDRSTRLEN]{};
        const char* ip = ::inet_ntop(AF_INET, &client_address.sin_addr,
                                      address_text, sizeof(address_text));
        std::cout << "[accept] " << (ip != nullptr ? ip : "unknown") << ':'
                  << ntohs(client_address.sin_port) << " fd=" << client_fd
                  << std::endl;

        start_session(client_fd);
    }
}

void ProxyServer::start_session(int client_fd) {
    const auto id = next_session_id_++;
    const Endpoint client{next_endpoint_id_++, client_fd};
    const Endpoint upstream{next_endpoint_id_++, -1};
    auto& session = sessions_.try_emplace(id, id, client, upstream, buffer_limit).first->second;

    session.upstream.fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (session.upstream.fd == -1) {
        log_system_error("socket(upstream)");
        close_session(id, "upstream socket failed");
        return;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(upstream_port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int result = ::connect(session.upstream.fd,
                                 reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    if (result == -1 && errno != EINPROGRESS) {
        log_system_error("connect(upstream)");
        close_session(id, "upstream connect failed");
        return;
    }

    if (!register_endpoint(session, EndpointRole::Client, EPOLLRDHUP) ||
        !register_endpoint(session, EndpointRole::Upstream, EPOLLOUT | EPOLLRDHUP)) {
        close_session(id, "endpoint registration failed");
        return;
    }

    if (result == 0) {
        on_upstream_connected(session);
    }
}

bool ProxyServer::register_endpoint(const Session& session, EndpointRole role, std::uint32_t events) {
    const auto& endpoint = role == EndpointRole::Client ? session.client : session.upstream;
    if (!set_endpoint_events(EPOLL_CTL_ADD, endpoint, events)) {
        return false;
    }
    registrations_.emplace(endpoint.id, Registration{session.id, role});
    return true;
}

bool ProxyServer::set_endpoint_events(int operation, const Endpoint& endpoint, std::uint32_t events) {
    epoll_event event{};
    event.events = events;
    event.data.u64 = endpoint.id;
    if (::epoll_ctl(epoll_fd_, operation, endpoint.fd, &event) == -1) {
        log_system_error(operation == EPOLL_CTL_ADD ? "epoll_ctl(ADD endpoint)" : "epoll_ctl(MOD endpoint)");
        return false;
    }
    return true;
}

void ProxyServer::handle_endpoint_event(std::uint64_t endpoint_id, std::uint32_t events) {
    const auto registration = registrations_.find(endpoint_id);
    if (registration == registrations_.end()) {
        return;  // Another event in this batch may have closed the session.
    }
    const auto [id, role] = registration->second;
    auto& session = sessions_.at(id);

    if (role == EndpointRole::Upstream && session.state == Session::State::Connecting &&
        (events & (EPOLLOUT | closed_events)) != 0) {
        int error = 0;
        socklen_t length = sizeof(error);
        if (::getsockopt(session.upstream.fd, SOL_SOCKET, SO_ERROR, &error, &length) == -1) {
            log_system_error("getsockopt(SO_ERROR)");
            close_session(id, "could not check upstream connect");
            return;
        }
        if (error != 0) {
            log_system_error("connect(upstream, SO_ERROR)", error);
            close_session(id, "upstream connect failed");
            return;
        }
        if (!on_upstream_connected(session)) {
            return;
        }
    }

    if ((events & closed_events) != 0) {
        close_session(id, role == EndpointRole::Client ? "client disconnected" : "upstream disconnected");
        return;
    }

    if (role == EndpointRole::Client && session.state == Session::State::Connected &&
        (events & EPOLLIN) != 0) {
        // Until relay is implemented, observe readiness once without consuming bytes.
        if (!set_endpoint_events(EPOLL_CTL_MOD, session.client, EPOLLRDHUP)) {
            close_session(id, "could not disable temporary client read interest");
            return;
        }
        std::cout << "[client-ready] session=" << id << std::endl;
    }
}

bool ProxyServer::on_upstream_connected(Session& session) {
    if (!set_endpoint_events(EPOLL_CTL_MOD, session.upstream, EPOLLRDHUP) ||
        !set_endpoint_events(EPOLL_CTL_MOD, session.client, EPOLLIN | EPOLLRDHUP)) {
        close_session(session.id, "could not enable client reads");
        return false;
    }
    session.state = Session::State::Connected;
    std::cout << "[connected] session=" << session.id << std::endl;
    return true;
}

void ProxyServer::close_session(std::uint64_t session_id, const char* reason) noexcept {
    const auto entry = sessions_.find(session_id);
    if (entry == sessions_.end()) {
        return;
    }
    const auto& session = entry->second;
    for (const auto endpoint : {session.client, session.upstream}) {
        if (registrations_.erase(endpoint.id) != 0) {
            if (::epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, endpoint.fd, nullptr) == -1) {
                log_system_error("epoll_ctl(DEL endpoint)");
            }
        }
        if (endpoint.fd != -1) {
            ::close(endpoint.fd);
        }
    }
    sessions_.erase(entry);
    std::cout << "[close] session=" << session_id << ' ' << reason << std::endl;
}

void ProxyServer::close_resources() noexcept {
    while (!sessions_.empty()) {
        close_session(sessions_.begin()->first, "server stopped");
    }
    if (epoll_fd_ != -1) {
        ::close(epoll_fd_);
        epoll_fd_ = -1;
    }
    if (listen_fd_ != -1) {
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
}
