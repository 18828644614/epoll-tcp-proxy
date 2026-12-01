#include "session.h"

Session::Session(std::size_t buffer_limit) noexcept
    : to_upstream(buffer_limit), to_client(buffer_limit) {}
