#include "buffer.h"
#include "session.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void expect_bytes(const Buffer& buffer, std::string_view expected, const char* message) {
    expect(buffer.size() == expected.size() &&
               (expected.empty() || std::string_view(buffer.data(), buffer.size()) == expected),
           message);
}

void test_compact_and_reuse() {
    Buffer buffer(8);
    expect(buffer.data() == nullptr && buffer.remaining_capacity() == 8, "new buffer is empty");
    expect(buffer.append("AB\0DEF", 6), "append binary data");
    buffer.consume(2);
    expect_bytes(buffer, {"\0DEF", 4}, "partial consume keeps the unread bytes");
    expect(buffer.remaining_capacity() == 4, "remaining capacity includes consumed space");

    expect(buffer.append("g", 1), "append into free space at the tail");
    expect(buffer.append("hij", 3), "append after compaction");
    expect_bytes(buffer, {"\0DEFghij", 8}, "compaction preserves byte order");
    expect(buffer.remaining_capacity() == 0, "full buffer has no remaining capacity");
    expect(!buffer.append("k", 1), "reject an append past the limit");
    expect_bytes(buffer, {"\0DEFghij", 8}, "rejected append preserves existing bytes");

    buffer.consume(1);
    expect(!buffer.append("kl", 2), "reject the whole append when only one byte fits");
    expect_bytes(buffer, "DEFghij", "rejected append does not write a partial result");

    buffer.consume(buffer.size());
    expect(buffer.data() == nullptr && buffer.remaining_capacity() == 8, "consuming all empties the buffer");
    expect(buffer.append("12345678", 8), "reuse the full capacity after consuming all");
    expect_bytes(buffer, "12345678", "reused buffer contains only new bytes");
}

void test_grow_after_consuming() {
    Buffer buffer(1600);
    std::string first(1000, 'a');
    first.back() = '\0';
    const std::string second(800, 'b');

    expect(buffer.append(first.data(), first.size()), "append the first block");
    buffer.consume(200);
    expect(buffer.append(second.data(), second.size()), "grow up to the capacity limit");
    expect_bytes(buffer, first.substr(200) + second, "growth preserves unread bytes and order");
    expect(buffer.remaining_capacity() == 0, "growth respects the hard limit");
}

void test_empty_append_and_session() {
    Buffer buffer(0);
    expect(buffer.append(nullptr, 0), "a zero-byte append is a no-op");
    buffer.consume(0);
    expect(!buffer.append("x", 1) && buffer.size() == 0, "zero limit rejects all data");

    Session session(1, Endpoint{1, -1}, Endpoint{2, -1}, 3);
    expect(session.to_upstream.remaining_capacity() == 3 &&
               session.to_client.remaining_capacity() == 3,
           "session applies the limit to each direction");
    expect(session.to_upstream.append("up", 2), "append upstream data");
    expect(session.to_client.size() == 0, "upstream data does not affect the client buffer");
    expect(session.to_client.append("down", 3), "append client data independently");
    expect_bytes(session.to_upstream, "up", "client data does not affect the upstream buffer");
    expect_bytes(session.to_client, "dow", "client buffer keeps its own bytes");
}

}  // namespace

int main() {
    test_compact_and_reuse();
    test_grow_after_consuming();
    test_empty_append_and_session();
}
