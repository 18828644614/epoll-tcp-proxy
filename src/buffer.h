#pragma once

#include <cstddef>
#include <memory>

class Buffer {
public:
    explicit Buffer(std::size_t limit) noexcept;

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    // Returns nullptr when empty. Use the pointer only until the next mutation.
    const char* data() const noexcept;
    std::size_t size() const noexcept;
    std::size_t remaining_capacity() const noexcept;

    // Source must not overlap this buffer. Returns false if count exceeds the remaining capacity.
    bool append(const char* source, std::size_t count);

    // count must not exceed size().
    void consume(std::size_t count) noexcept;

private:
    std::unique_ptr<char[]> storage_;
    std::size_t capacity_ = 0;
    std::size_t read_index_ = 0;
    std::size_t write_index_ = 0;
    std::size_t limit_;
};
