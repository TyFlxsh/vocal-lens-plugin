#pragma once
// Lends one object at a time to the audio thread, which never waits, allocates or frees.
// The other side swaps the object; the old one is freed only when the audio thread has let go of it.

#include <atomic>
#include <memory>
#include <vector>

namespace vl
{
template <typename T>
class Lend
{
public:
    // Everything except the audio thread. The caller holds the engine's lock.
    void give (std::shared_ptr<T> next)
    {
        if (owner != nullptr) old.push_back (owner);
        owner = std::move (next);
        offered = owner.get();
        collect();
    }

    void collect()
    {
        // `seen` before `kept`: the audio thread moves a pointer from the first to the second, so it cannot slip through between the two
        std::erase_if (old, [this] (auto& p) { return seen != p.get() && kept != p.get(); });
    }

    const std::shared_ptr<T>& current() const { return owner; }
    size_t waiting() const                    { return old.size(); }

    // Audio thread. The object may be read until look() is called again, or for as long as it is kept.
    T* look() noexcept
    {
        auto* p = offered.load();
        seen = p;
        return offered == p ? p : kept.load();          // swapped this very moment: stay with the old one, the next block gets the new one
    }

    void keep (T* p) noexcept { kept = p; }

private:
    std::shared_ptr<T> owner;
    std::vector<std::shared_ptr<T>> old;
    std::atomic<T*> offered { nullptr }, seen { nullptr }, kept { nullptr };
};
}
