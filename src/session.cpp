#include "session.h"

Session::Session(std::uint64_t session_id, Endpoint client_endpoint,
                 Endpoint upstream_endpoint, std::size_t buffer_limit) noexcept
    : id(session_id), client(client_endpoint), upstream(upstream_endpoint),
      to_upstream(buffer_limit), to_client(buffer_limit) {}
