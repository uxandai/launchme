#include "plugins/manager.hpp"
#include <iostream>
#include <unistd.h>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("launchme-plugins-" + std::to_string(getpid()));
    if (!fs::create_directory(root)) return 2;
    struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); } } cleanup{root};
    try {
        for (const bool first : {true, false}) {
            plugins::Manager manager(root);
            manager.load();
            for (const std::string id : {"launchme.howlongtobeat", "launchme.achievements"}) {
                manager.ensureBundled(id, fs::path(argv[1]) / (id + ".zip"));
                const auto snapshot = manager.snapshot();
                const auto* plugin = snapshot.find(id);
                if (!plugin || !plugin->error.empty() || plugin->enabled != first) return 3;
                if (first) manager.enable(id, false);
            }
        }
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 4; }
    return 0;
}
