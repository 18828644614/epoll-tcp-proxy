#pragma once

#include "buffer.h"

#include <cstddef>
#include <cstdint>

struct Endpoint {
    std::uint64_t id;
    int fd;
    std::uint32_t events = 0;
};

struct Session {
    enum class State { Connecting, Connected };

    Session(std::uint64_t session_id, Endpoint client_endpoint,
            Endpoint upstream_endpoint, std::size_t buffer_limit) noexcept;

    std::uint64_t id;
    State state = State::Connecting;
    Endpoint client;
    Endpoint upstream;

    Buffer to_upstream;  // Client -> upstream.
    Buffer to_client;    // Upstream -> client.
};
