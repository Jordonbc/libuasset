#include "blake3.hpp"

#include <blake3.h>

#include <memory>
#include <utility>

namespace libuasset {

class Blake3Hasher {
public:
    Blake3Hasher();
    ~Blake3Hasher();
    Blake3Hasher(const Blake3Hasher&) = delete;
    Blake3Hasher& operator=(const Blake3Hasher&) = delete;
    Blake3Hasher(Blake3Hasher&& other) noexcept;
    Blake3Hasher& operator=(Blake3Hasher&& other) noexcept;

    void update(std::span<const std::uint8_t> data);
    std::array<std::uint8_t, 32> finalize_32() const;
    std::array<std::uint8_t, 20> finalize_20() const;

private:
    blake3_hasher hasher_;
};

Blake3Hasher::Blake3Hasher() { blake3_hasher_init(&hasher_); }
Blake3Hasher::~Blake3Hasher() = default;
Blake3Hasher::Blake3Hasher(Blake3Hasher&& other) noexcept : hasher_(other.hasher_) {}
Blake3Hasher& Blake3Hasher::operator=(Blake3Hasher&& other) noexcept {
    if (this != &other) {
        hasher_ = other.hasher_;
    }
    return *this;
}

void Blake3Hasher::update(std::span<const std::uint8_t> data) {
    if (!data.empty()) {
        blake3_hasher_update(&hasher_, data.data(), data.size());
    }
}

std::array<std::uint8_t, 32> Blake3Hasher::finalize_32() const {
    std::array<std::uint8_t, 32> output{};
    blake3_hasher_finalize(&hasher_, output.data(), output.size());
    return output;
}

std::array<std::uint8_t, 20> Blake3Hasher::finalize_20() const {
    std::array<std::uint8_t, 20> output{};
    blake3_hasher_finalize(&hasher_, output.data(), output.size());
    return output;
}

std::array<std::uint8_t, 32> blake3_32(std::span<const std::uint8_t> data) {
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    if (!data.empty()) {
        blake3_hasher_update(&hasher, data.data(), data.size());
    }
    std::array<std::uint8_t, 32> output{};
    blake3_hasher_finalize(&hasher, output.data(), output.size());
    return output;
}

std::array<std::uint8_t, 20> blake3_20(std::span<const std::uint8_t> data) {
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    if (!data.empty()) {
        blake3_hasher_update(&hasher, data.data(), data.size());
    }
    std::array<std::uint8_t, 20> output{};
    blake3_hasher_finalize(&hasher, output.data(), output.size());
    return output;
}

std::array<std::uint8_t, 32> blake3_32(const std::uint8_t* data, std::size_t size) {
    return blake3_32(std::span<const std::uint8_t>(data, size));
}

std::array<std::uint8_t, 20> blake3_20(const std::uint8_t* data, std::size_t size) {
    return blake3_20(std::span<const std::uint8_t>(data, size));
}

} // namespace libuasset
