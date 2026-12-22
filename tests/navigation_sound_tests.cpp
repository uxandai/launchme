// The rules of the moves' sounds (src/platform/navigation_sound.hpp): weights, quiet runs, landing, list ends.
#include "../src/platform/navigation_sound.hpp"
#include <iostream>

using namespace navigation_sound;

int main() {
    const auto quiet = [](Tone tone) { tone.volume *= run_volume; return tone; };
    {   // Single presses: whole; a subsection lower and quieter.
        Run run;
        if (run.step(Weight::main, 1000) != main_tone || run.step(Weight::main, 1400) != main_tone) return 1;
        if (run.step(Weight::minor, 1800) != minor_tone || run.settle(9000)) return 2;
        if (minor_tone.pitch >= 1 || minor_tone.volume >= 1 || edge_tone.pitch >= minor_tone.pitch) return 3;
    }
    {   // Held: first whole, then quiet, the last whole on release and only once.
        Run run;
        run.hold(5);
        if (run.step(Weight::main, 1000) != main_tone) return 10;
        for (uint64_t at = 1280; at < 1500; at += 33) {
            run.hold(5); // The key repeats.
            if (run.step(Weight::main, at) != quiet(main_tone) || run.settle(at + 16)) return 11;
        }
        run.release(6); // Another key: nothing.
        if (run.settle(1500)) return 12;
        run.release(5);
        if (run.settle(1501) != main_tone || run.settle(1520)) return 13;
        run.hold(5);
        if (run.step(Weight::main, 1530) != main_tone) return 14; // A new press starts whole.
        run.release(5);
        if (run.settle(3000)) return 15; // One step was no run.
    }
    {   // A run into the end of the list: the low sound instead of the landing, once per press.
        Run run;
        run.hold(5);
        run.step(Weight::main, 1000); run.step(Weight::main, 1280);
        if (run.edge(1313) != edge_tone || run.edge(1346) || run.edge(2400)) return 20;
        run.release(5);
        if (run.settle(2500)) return 21;
        run.hold(5);
        if (run.edge(2600) != edge_tone) return 22;
        run.release(5); run.hold(7);
        if (run.step(Weight::main, 2700) != main_tone) return 23;
    }
    {   // The wheel: no direction held, quick steps are a run that lands by itself.
        Run run;
        run.step(Weight::minor, 1000);
        if (run.step(Weight::minor, 1040) != quiet(minor_tone) || run.settle(1100)) return 30;
        if (run.settle(1040 + settle_free) != minor_tone) return 31;
        run.step(Weight::main, 3000); run.step(Weight::main, 3040); run.drop();
        if (run.settle(9000)) return 32;
    }
    std::cout << "Move sounds: weights, runs, landing and list ends passed\n";
    return 0;
}
