// Standalone test for lib/RecompFrontend/recompinput/include/recompinput/seats.h (which controller
// is player 1-4 for a splitscreen session). Not part of the game build. From the repo root, in a
// shell with the MSVC environment (vcvarsall.bat x64), the same one build_game.bat sets up:
//
//   portable-llvm\LLVM-19.1.3-Windows-X64\bin\clang++.exe -std=c++20 -Wall -Wextra
//       -I lib/RecompFrontend/recompinput/include tests/splitscreen_seats_test.cpp
//       -o splitscreen_seats_test.exe
//   splitscreen_seats_test.exe
//
// Exit code 0 = all pass. The automated play-tests cannot cover this: their virtual pads bypass
// the host's controller assignment entirely (recomp_set_splitscreen_player_count returns early).
#include "recompinput/seats.h"
#include <cstdio>

using namespace recompinput::seats;

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// Stand-in controllers: only their addresses are used, as handles.
static char pad_a, pad_b, pad_c, pad_d, pad_e;
static const void* const A = &pad_a;
static const void* const B = &pad_b;
static const void* const C = &pad_c;
static const void* const D = &pad_d;
static const void* const E = &pad_e;

static const char* name(const void* h) {
    return h == A ? "A" : h == B ? "B" : h == C ? "C" : h == D ? "D" : h == E ? "E" : h == nullptr ? "-" : "?";
}

static std::vector<Pad> sorted(std::vector<Pad> pads) {
    sort_pads(pads);
    return pads;
}

static bool order_is(const std::vector<const void*>& got, std::initializer_list<const void*> want) {
    if (got.size() != want.size()) {
        return false;
    }
    size_t i = 0;
    for (const void* w : want) {
        if (got[i++] != w) {
            return false;
        }
    }
    return true;
}

static void print_order(const char* label, const std::vector<const void*>& v) {
    std::printf("  %s:", label);
    for (const void* h : v) {
        std::printf(" %s", name(h));
    }
    std::printf("\n");
}

int main() {
    // 1. Session start: seats follow SDL's player index, not the order the pads were detected in.
    {
        std::vector<Pad> detected = { { C, 2, 7 }, { A, 0, 9 }, { B, 1, 3 } };
        Seats s = take(sorted(detected));
        CHECK(order_is(slot_order(s), { A, B, C }), "seats by player index");
        print_order("start, detected C,A,B with indices 2,0,1", slot_order(s));
    }
    // 2. Pads with no index come after numbered ones, in connection order.
    {
        std::vector<Pad> detected = { { D, -1, 20 }, { C, -1, 5 }, { B, 1, 9 }, { A, 0, 30 } };
        Seats s = take(sorted(detected));
        CHECK(order_is(slot_order(s), { A, B, C, D }), "unnumbered last, by instance id");
    }
    // 3. Equal indices fall back to connection order.
    {
        std::vector<Pad> detected = { { B, 0, 9 }, { A, 0, 4 } };
        CHECK(order_is(slot_order(take(sorted(detected))), { A, B }), "tie by instance id");
    }
    // 4. The reported bug: after an area change the order the host sees is different (another
    //    pad moved first, or its index changed). Seats taken at the start do not follow it.
    {
        Seats s = take(sorted({ { A, 0, 1 }, { B, 1, 2 }, { C, 2, 3 } }));
        std::vector<Pad> later = sorted({ { C, 0, 3 }, { A, 1, 1 }, { B, 2, 2 } });
        CHECK(!reconcile(s, later), "same pads, new indices: nothing changes");
        CHECK(order_is(slot_order(s), { A, B, C }), "players keep their numbers across map loads");
        print_order("after a map load with indices reshuffled", slot_order(s));
    }
    // 5. Player 2's pad drops out: the others close up for that map, its seat stays vacant, and
    //    the reconnected pad (a new handle, D) goes straight back to seat 2.
    {
        Seats s = take(sorted({ { A, 0, 1 }, { B, 1, 2 }, { C, 2, 3 } }));
        CHECK(reconcile(s, sorted({ { A, 0, 1 }, { C, 2, 3 } })), "B gone is a change");
        CHECK(s.size() == 3 && s[1] == nullptr, "B's seat is vacant, not removed");
        CHECK(order_is(slot_order(s), { A, C }), "two players while B is away");
        CHECK(reconcile(s, sorted({ { A, 0, 1 }, { C, 2, 3 }, { D, 1, 8 } })), "D arriving is a change");
        CHECK(order_is(slot_order(s), { A, D, C }), "the reconnected pad is player 2 again");
        print_order("player 2 reconnected", slot_order(s));
    }
    // 6. A new pad with no vacant seat joins as the next player, whatever its index.
    {
        Seats s = take(sorted({ { B, 1, 2 }, { C, 2, 3 } }));
        reconcile(s, sorted({ { A, 0, 9 }, { B, 1, 2 }, { C, 2, 3 } }));
        CHECK(order_is(slot_order(s), { B, C, A }), "late joiner appended, nobody renumbered");
    }
    // 7. Two vacancies: returning pads fill them in seat order.
    {
        Seats s = take(sorted({ { A, 0, 1 }, { B, 1, 2 }, { C, 2, 3 }, { D, 3, 4 } }));
        reconcile(s, sorted({ { A, 0, 1 }, { D, 3, 4 } }));
        CHECK(order_is(slot_order(s), { A, D }), "two away");
        reconcile(s, sorted({ { A, 0, 1 }, { D, 3, 4 }, { E, 1, 9 } }));
        CHECK(order_is(slot_order(s), { A, E, D }), "first returner takes seat 2");
        CHECK(s.size() == 4 && s[2] == nullptr, "seat 3 still vacant");
    }
    // 8. A benched pad (LEAVE GAME) is left out of the pads in play, so its seat goes vacant.
    {
        Seats s = take(sorted({ { A, 0, 1 }, { B, 1, 2 }, { C, 2, 3 } }));
        reconcile(s, sorted({ { A, 0, 1 }, { C, 2, 3 } }));
        CHECK(order_is(slot_order(s), { A, C }), "benched B out, C becomes the second slot");
    }
    // 9. No pads at all, then some.
    {
        Seats s = take({});
        CHECK(slot_order(s).empty(), "empty session");
        CHECK(reconcile(s, sorted({ { B, 1, 2 }, { A, 0, 1 } })), "pads arriving");
        CHECK(order_is(slot_order(s), { A, B }), "arrivals seated in index order");
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
