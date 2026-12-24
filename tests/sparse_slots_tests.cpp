#include "../src/ui/sparse_slots.hpp"

#include <iostream>

namespace {
struct Slot { int value = 0; };
int failed(int code) { std::cerr << "sparse slots: check " << code << '\n'; return code; }
}

int main() {
    SparseSlots<Slot> slots;
    slots.resize(10000);
    const auto& read = slots;
    // Reading makes nothing; writing makes that slot only.
    if (read[7].value != 0 || read.find(7) || slots.find(7) || slots.live() != 0 || slots.size() != 10000) return failed(1);
    slots[7].value = 7; slots[9000].value = 9; slots[3].value = 3;
    if (slots.live() != 3 || read[7].value != 7 || !read.find(9000) || slots.find(10001)) return failed(2);
    int sum = 0;
    for (auto& slot : slots) sum += slot.value;
    for (const auto& slot : read) sum += slot.value;
    if (sum != 38) return failed(3);
    // A reference holds while others come and the list grows.
    Slot& kept = slots[7];
    for (size_t i = 100; i < 200; ++i) slots[i].value = 1;
    slots.resize(20000);
    if (&kept != slots.find(7) || slots.live() != 103) return failed(4);
    // Emptied slots go with prune, the used ones stay.
    for (size_t i = 100; i < 200; ++i) slots.drop(i);
    slots.drop(5000); // Never made.
    if (slots.live() != 103) return failed(5);
    slots.prune([](const Slot& slot) { return !slot.value; });
    if (slots.live() != 3 || slots.find(150) || &kept != slots.find(7)) return failed(6);
    // A new order moves the slots, not what is in them.
    slots.remap({9000, 7, 123456, 5});
    if (slots.size() != 4 || slots.live() != 2 || read[0].value != 9 || slots.find(1) != &kept || slots.find(2) || slots.find(3)) return failed(7);
    slots.resize(1);
    if (slots.live() != 1 || slots.used().front() != 0) return failed(8);
    slots.clear();
    if (!slots.empty() || slots.live() != 0) return failed(9);
    return 0;
}
