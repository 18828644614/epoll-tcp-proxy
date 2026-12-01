#include "buffer.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <utility>

Buffer::Buffer(std::size_t limit) noexcept : limit_(limit) {}

const char* Buffer::data() const noexcept {
    return size() == 0 ? nullptr : storage_.get() + read_index_;
}

std::size_t Buffer::size() const noexcept {
    return write_index_ - read_index_;
}

std::size_t Buffer::remaining_capacity() const noexcept {
    return limit_ - size();
}

bool Buffer::append(const char* source, std::size_t count) {
    if (count == 0) {
        return true;
    }
    if (count > remaining_capacity()) {
        return false;
    }

    if (count > capacity_ - write_index_) {
        const std::size_t readable = size();
        if (count <= capacity_ - readable) {
            std::memmove(storage_.get(), data(), readable);
        } else {
            constexpr std::size_t initial_capacity = 1024;
            const std::size_t growth_capacity = capacity_ == 0
                ? std::min(initial_capacity, limit_)
                : capacity_ + std::min(capacity_, limit_ - capacity_);
            const std::size_t new_capacity = std::max(readable + count, growth_capacity);
            std::unique_ptr<char[]> storage(new char[new_capacity]);
            if (readable != 0) {
                std::memcpy(storage.get(), data(), readable);
            }
            storage_ = std::move(storage);
            capacity_ = new_capacity;
        }
        read_index_ = 0;
        write_index_ = readable;
    }

    std::memcpy(storage_.get() + write_index_, source, count);
    write_index_ += count;
    return true;
}

void Buffer::consume(std::size_t count) noexcept {
    assert(count <= size());
    read_index_ += count;
    if (read_index_ == write_index_) {
        read_index_ = 0;
        write_index_ = 0;
    }
}
