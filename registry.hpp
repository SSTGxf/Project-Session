#pragma once
#include <cstdint>
#include <optional>

namespace session {
// One active two-seat lobby per game instance. Game-thread use only.
// These IDs are internal and must not be treated as guest pointers.
class Registry {
public:
    using Id = std::uint64_t;
    struct Handle {
        Id generation;
        bool operator==(const Handle&) const = default;
    };
    struct Roster {
        Id local;
        std::optional<Id> remote;
    };

    std::optional<Handle> create(Id local) {
        if (!local || active_ || generation_ == UINT64_MAX) return {};
        active_ = Roster{local, std::nullopt};
        return Handle{++generation_};
    }
    std::optional<Roster> lookup(Handle h) const {
        return h.generation == generation_ ? active_ : std::nullopt;
    }
    bool join(Handle h, Id remote) {
        if (!lookup(h) || !remote || remote == active_->local) return false;
        if (active_->remote) return active_->remote == remote;
        active_->remote = remote;
        return true;
    }
    bool leave(Handle h, Id remote) {
        if (!lookup(h) || active_->remote != remote) return false;
        active_->remote.reset();
        return true;
    }
    bool destroy(Handle h) {
        if (!lookup(h)) return false;
        active_.reset();
        return true;
    }
private:
    Id generation_ = 0;
    std::optional<Roster> active_;
};
}
