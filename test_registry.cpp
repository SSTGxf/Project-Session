#include "registry.hpp"
#include <stdexcept>
#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

int main() {
    session::Registry registry;
    REQUIRE(!registry.create(0));
    auto first = registry.create(12).value();
    REQUIRE(!registry.create(13));
    REQUIRE(registry.lookup(first)->local == 12);
    REQUIRE(!registry.join(first, 0));
    REQUIRE(!registry.join(first, 12));
    REQUIRE(registry.join(first, 24));
    REQUIRE(registry.join(first, 24));
    REQUIRE(!registry.join(first, 36));
    REQUIRE(!registry.leave(first, 36));
    REQUIRE(registry.lookup(first)->remote == 24);
    REQUIRE(registry.leave(first, 24));
    REQUIRE(!registry.lookup(first)->remote);
    REQUIRE(registry.join(first, 36));
    REQUIRE(registry.destroy(first));
    REQUIRE(!registry.lookup(first));
    auto second = registry.create(12).value();
    REQUIRE(first != second);
    REQUIRE(!registry.join(first, 24));
    REQUIRE(!registry.destroy(first));
    REQUIRE(!registry.lookup(second)->remote);
    REQUIRE(registry.destroy(second));
}
