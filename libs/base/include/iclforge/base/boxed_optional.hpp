#pragma once

#include <memory>
#include <optional>
#include <utility>

// BoxedOptional<T>: an optional value that is held on the heap. It copies its value, as
// std::optional does, but its own size does not depend on T.
//
// The public configuration structures use it for settings that are still experimental. Such a
// setting can then change, or get more fields, and the structure that holds it keeps its layout. A
// program that does not set the value is not affected (docs/library/api-stability.md).

namespace iclforge::inline v1::base {

template <typename T>
class BoxedOptional {
   public:
    BoxedOptional() noexcept = default;
    // Implicit, as the constructors of std::optional are.
    BoxedOptional(std::nullopt_t) noexcept {}
    BoxedOptional(const T& value) : value_(std::make_unique<T>(value)) {}
    BoxedOptional(T&& value) : value_(std::make_unique<T>(std::move(value))) {}

    BoxedOptional(const BoxedOptional& other)
        : value_(other.value_ ? std::make_unique<T>(*other.value_) : nullptr) {}
    BoxedOptional(BoxedOptional&&) noexcept = default;
    BoxedOptional& operator=(const BoxedOptional& other) {
        if (this != &other) {
            value_ = other.value_ ? std::make_unique<T>(*other.value_) : nullptr;
        }
        return *this;
    }
    BoxedOptional& operator=(BoxedOptional&&) noexcept = default;
    ~BoxedOptional() = default;

    [[nodiscard]] bool has_value() const noexcept { return value_ != nullptr; }
    [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

    // There must be a value.
    [[nodiscard]] T& operator*() noexcept { return *value_; }
    [[nodiscard]] const T& operator*() const noexcept { return *value_; }
    [[nodiscard]] T* operator->() noexcept { return value_.get(); }
    [[nodiscard]] const T* operator->() const noexcept { return value_.get(); }

    // Replaces the value with T{args...}.
    template <typename... Args>
    T& emplace(Args&&... args) {
        value_ = std::make_unique<T>(std::forward<Args>(args)...);
        return *value_;
    }
    void reset() noexcept { value_.reset(); }

   private:
    std::unique_ptr<T> value_;
};

}  // namespace iclforge::base
