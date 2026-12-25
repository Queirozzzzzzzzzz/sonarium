#pragma once

#include <memory>
#include <utility>

namespace sonarium {

/** A value that shares its storage between copies until one of them is edited.

    Copying a project for undo or preview is therefore cheap, and `sameAs` tells in constant time
    whether a part changed. Not thread-safe: use on the message thread, or on a private copy. */
template <typename T>
class Cow {
public:
    Cow() : value(std::make_shared<T>()) {}
    Cow(T initial) : value(std::make_shared<T>(std::move(initial))) {}

    const T& operator*() const noexcept { return *value; }
    const T* operator->() const noexcept { return value.get(); }

    /** Write access. Detaches from other copies first. */
    T& edit() {
        if (value.use_count() != 1)
            value = std::make_shared<T>(*value);
        return *value;
    }

    /** Identity of the storage, usable as a cache key while a copy of this Cow is alive. */
    const void* identity() const noexcept { return value.get(); }
    bool sameAs(const Cow& other) const noexcept { return value == other.value; }
    bool operator==(const Cow& other) const { return sameAs(other) || *value == *other.value; }

private:
    std::shared_ptr<T> value;
};

} // namespace sonarium
