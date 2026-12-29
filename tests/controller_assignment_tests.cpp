#include "takeover/controller_assignment.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>

namespace {

using takeover::ControllerBinding;
using takeover::Player;
using Bindings = std::array<std::optional<ControllerBinding>, 2>;
int failures{};

void check(bool condition, std::string_view label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        ++failures;
    }
}

void assigned_cases() {
    using takeover::resolve_assigned_side;
    const Bindings swapped{ControllerBinding{3, true}, ControllerBinding{0, true}};
    check(resolve_assigned_side(3, swapped) == Player::P1, "controller 3 can explicitly belong to P1");
    check(resolve_assigned_side(0, swapped) == Player::P2, "controller 0 can explicitly belong to P2");
    check(!resolve_assigned_side(1, swapped), "an unlisted controller has no assigned side");
    check(!resolve_assigned_side(2, swapped), "controller 2 is not guessed from its quadrant");

    const Bindings other_order{ControllerBinding{1, true}, ControllerBinding{2, true}};
    check(resolve_assigned_side(1, other_order) == Player::P1, "explicit P1 assignment accepts controller 1");
    check(resolve_assigned_side(2, other_order) == Player::P2, "explicit P2 assignment accepts controller 2");
    const Bindings reassigned{ControllerBinding{0, true}, ControllerBinding{3, true}};
    check(resolve_assigned_side(0, reassigned) == Player::P1, "side follows updated controller assignment");
    check(resolve_assigned_side(3, reassigned) == Player::P2, "previous assignment grants no stale side authority");

    const Bindings duplicate{ControllerBinding{3, true}, ControllerBinding{3, true}};
    check(!resolve_assigned_side(3, duplicate), "duplicate assigned pads are ambiguous");
    check(!resolve_assigned_side(0, duplicate), "duplicate peer assignments do not assign another controller");
}

void unassigned_cases() {
    using takeover::resolve_assigned_side;
    const Bindings p1_only{ControllerBinding{3, true}, ControllerBinding{255, false}};
    check(resolve_assigned_side(3, p1_only) == Player::P1, "unassigned peer sentinel does not invalidate a known P1 assignment");
    const Bindings p2_only{ControllerBinding{7, false}, ControllerBinding{0, true}};
    check(resolve_assigned_side(0, p2_only) == Player::P2, "unassigned first record ignores its invalid pad sentinel");
    const Bindings unassigned_duplicate{ControllerBinding{2, false}, ControllerBinding{2, true}};
    check(resolve_assigned_side(2, unassigned_duplicate) == Player::P2, "an unassigned pad value does not create duplicate authority");
    const Bindings no_assignments{ControllerBinding{0, false}, ControllerBinding{3, false}};
    check(!resolve_assigned_side(0, no_assignments), "readable unassigned records grant no side");
    const Bindings lost_assignment{ControllerBinding{3, false}, ControllerBinding{0, true}};
    check(!resolve_assigned_side(3, lost_assignment), "assignment loss immediately removes the former side");
}

void unknown_cases() {
    using takeover::resolve_assigned_side;
    const Bindings first_unknown{std::nullopt, ControllerBinding{0, true}};
    check(!resolve_assigned_side(0, first_unknown), "known P2 cannot hide an unreadable P1 record");
    const Bindings second_unknown{ControllerBinding{3, true}, std::nullopt};
    check(!resolve_assigned_side(3, second_unknown), "known P1 cannot hide an unreadable P2 record");
    check(!resolve_assigned_side(0, Bindings{}), "missing both native assignment records grants no side");

    const Bindings invalid_peer{ControllerBinding{3, true}, ControllerBinding{4, true}};
    check(!resolve_assigned_side(3, invalid_peer), "assigned invalid peer pad invalidates the assignment table");
    const Bindings invalid_first{ControllerBinding{255, true}, ControllerBinding{0, true}};
    check(!resolve_assigned_side(0, invalid_first), "assigned invalid first pad cannot be ignored");
    const Bindings known{ControllerBinding{3, true}, ControllerBinding{0, true}};
    for (const auto pad : {std::uint8_t{4}, std::uint8_t{7}, std::uint8_t{255}})
        check(!resolve_assigned_side(pad, known), "invalid main controller identity grants no side");
}

}  // namespace

int main() {
    assigned_cases();
    unassigned_cases();
    unknown_cases();
    if (failures != 0) return 1;
    std::cout << "Explicit controller assignment, reassignment, ambiguity, and loss cases passed\n";
    return 0;
}
