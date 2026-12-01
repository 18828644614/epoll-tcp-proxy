#pragma once

#include "buffer.h"

#include <cstddef>

struct Session {
    explicit Session(std::size_t buffer_limit) noexcept;

    Buffer to_upstream;  // Client -> upstream.
    Buffer to_client;    // Upstream -> client.
};
