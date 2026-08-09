#pragma once

#include <cstdint>
#include <expected>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gpio {
enum class Direction {
    Input,
    Output
};

enum class Error {
    NotExported,
    AlreadyExported,
    InvalidDirection,
    PinIsInput
};

std::expected<::gpio::Direction, Error> from_string(std::string_view value);
std::string_view to_string(::gpio::Direction direction);

class Pin {
public:
    void set_direction(Direction direction);
    Direction get_direction() const;

    std::expected<void, Error> set_value(bool value);
    bool get_value() const;

private:
    Direction m_direction = Direction::Output;
    bool m_value = false;
};

class Driver {
public:
    Driver() = default;

    Driver(const Driver &) = delete;
    Driver &operator=(const Driver &) = delete;

    std::expected<void, Error> export_pin(uint32_t pin);
    std::expected<void, Error> unexport_pin(uint32_t pin);
    bool is_exported(uint32_t pin) const;

    std::expected<void, Error> set_direction(uint32_t pin, Direction direction);
    std::expected<Direction, Error> get_direction(uint32_t pin) const;

    std::expected<void, Error> set_value(uint32_t pin, bool value);
    std::expected<bool, Error> get_value(uint32_t pin) const;

    std::vector<uint32_t> get_pins() const;

private:
    std::unordered_map<uint32_t, Pin> m_pins;
};
} // namespace gpio
