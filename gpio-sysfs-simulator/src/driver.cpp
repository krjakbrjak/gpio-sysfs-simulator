#include "driver.h"
#include <cctype>
#include <ranges>

namespace {
std::string_view trim(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) {
        value.remove_prefix(1);
    }
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
        value.remove_suffix(1);
    }
    return value;
}

constexpr std::string_view IN_DIRECTION = "in";
constexpr std::string_view OUT_DIRECTION = "out";
} // namespace

namespace gpio {
std::expected<::gpio::Direction, Error> from_string(std::string_view value) {
    if (auto trimmed = trim(value); trimmed == IN_DIRECTION) {
        return ::gpio::Direction::Input;
    } else if (trimmed == OUT_DIRECTION) {
        return ::gpio::Direction::Output;
    }
    return std::unexpected{Error::InvalidDirection};
}

std::string_view to_string(::gpio::Direction direction) {
    switch (direction) {
    case ::gpio::Direction::Input:
        return IN_DIRECTION;
    case ::gpio::Direction::Output:
    default:
        break;
    }

    return OUT_DIRECTION;
}

void Pin::set_direction(Direction direction) {
    m_direction = direction;
}

Direction Pin::get_direction() const {
    return m_direction;
}

std::expected<void, Error> Pin::set_value(bool value) {
    if (m_direction == Direction::Input) {
        return std::unexpected{Error::PinIsInput};
    }
    m_value = value;
    return {};
}

bool Pin::get_value() const {
    return m_value;
}

std::expected<void, Error> Driver::export_pin(uint32_t pin) {
    if (m_pins.contains(pin)) {
        return std::unexpected{Error::AlreadyExported};
    }
    m_pins[pin] = Pin{};
    return {};
}

std::expected<void, Error> Driver::unexport_pin(uint32_t pin) {
    if (m_pins.erase(pin) == 0) {
        return std::unexpected{Error::NotExported};
    }
    return {};
}

bool Driver::is_exported(uint32_t pin) const {
    return m_pins.contains(pin);
}

std::expected<void, Error> Driver::set_direction(uint32_t pin, Direction direction) {
    auto it = m_pins.find(pin);
    if (it == m_pins.end()) {
        return std::unexpected{Error::NotExported};
    }
    it->second.set_direction(direction);
    return {};
}

std::expected<Direction, Error> Driver::get_direction(uint32_t pin) const {
    auto it = m_pins.find(pin);
    if (it == m_pins.end()) {
        return std::unexpected{Error::NotExported};
    }
    return it->second.get_direction();
}

std::expected<void, Error> Driver::set_value(uint32_t pin, bool value) {
    auto it = m_pins.find(pin);
    if (it == m_pins.end()) {
        return std::unexpected{Error::NotExported};
    }
    return it->second.set_value(value);
}

std::expected<bool, Error> Driver::get_value(uint32_t pin) const {
    auto it = m_pins.find(pin);
    if (it == m_pins.end()) {
        return std::unexpected{Error::NotExported};
    }
    return it->second.get_value();
}

std::vector<uint32_t> Driver::get_pins() const {
    return m_pins | std::views::keys | std::ranges::to<std::vector>();
}
} // namespace gpio
