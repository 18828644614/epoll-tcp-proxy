#include "proxy_server.h"

#include <arpa/inet.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <utility>

namespace {

void log_system_error(const char* operation) {
    const int error = errno;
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
              << " (epoll LT, accept and close)" << std::endl;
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
    event.data.fd = listen_fd_;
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
            if (events[i].data.fd != listen_fd_) {
                continue;
            }
            if ((events[i].events & (EPOLLERR | EPOLLHUP)) != 0) {
                std::cerr << "[error] Listening socket reported an error or hangup\n";
                return EXIT_FAILURE;
            }
            if ((events[i].events & EPOLLIN) != 0 && !accept_clients()) {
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

        // 阶段 1：只验证接入，阶段 2 再把客户端交给 Session。
        if (::close(client_fd) == -1) {
            log_system_error("close(client)");
            return false;
        }
        std::cout << "[close] client fd=" << client_fd << std::endl;
    }
}

void ProxyServer::close_resources() noexcept {
    if (epoll_fd_ != -1) {
        ::close(epoll_fd_);
        epoll_fd_ = -1;
    }
    if (listen_fd_ != -1) {
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
}
