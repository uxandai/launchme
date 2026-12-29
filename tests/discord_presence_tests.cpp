// The game on the player's Discord profile against a Discord made up here: no pipe and no socket is opened.
#include "../src/net/discord_presence.hpp"
#include "../src/net/json.hpp"

#include <deque>
#include <iostream>
#include <vector>

namespace {
using namespace discord_presence;
using namespace std::chrono_literals;
int failures = 0;
void check(bool fine, const char* what) { if (!fine) { std::cerr << "failed: " << what << '\n'; ++failures; } }

struct Discord {
    std::mutex mutex;
    std::condition_variable news;
    std::vector<std::string> said; // Every packet, whole.
    int opened = 0, closed = 0;
    bool present = true, refuses = false;
    bool wait(const std::function<bool()>& done) {
        std::unique_lock lock(mutex);
        return news.wait_for(lock, 5s, done);
    }
    int count(std::string_view part) const {
        int found = 0;
        for (const auto& one : said) found += one.find(part) != one.npos;
        return found;
    }
};

class Fake final : public Channel {
public:
    explicit Fake(Discord& discord) : discord_(discord) {}
    ~Fake() override { std::lock_guard lock(discord_.mutex); ++discord_.closed; discord_.news.notify_all(); }
    bool write(std::string_view bytes) override {
        std::lock_guard lock(discord_.mutex);
        discord_.said.emplace_back(bytes);
        const auto op = static_cast<Op>(bytes[0]);
        if (op == Op::handshake) answers_.push_back(discord_.refuses ? Packet{Op::close, R"({"code":4000})"} : Packet{Op::frame, R"({"evt":"READY"})"});
        else if (op == Op::frame) answers_.push_back({Op::frame, "{}"});
        else if (op == Op::ping) answers_.push_back({Op::pong, "{}"});
        discord_.news.notify_all();
        return true;
    }
    std::optional<Packet> read(std::chrono::milliseconds) override {
        std::lock_guard lock(discord_.mutex);
        if (answers_.empty()) return std::nullopt;
        auto packet = std::move(answers_.front()); answers_.pop_front();
        return packet;
    }
private:
    Discord& discord_;
    std::deque<Packet> answers_;
};

void words() {
    check(pack(Op::frame, "{}") == std::string("\x01\0\0\0\x02\0\0\0{}", 10), "a packet's head");
    check(json::parse(handshake("123"), 1024).has_value() && handshake("123") == R"({"v":1,"client_id":"123"})", "the greeting");
    const auto command = activityCommand({"Say \"hi\"\n", 1700000000}, 42, 7);
    const auto read = json::parse(command, 4096);
    check(read.has_value() && command.find(R"(\"hi\")") != command.npos && command.find("\"start\":1700000000") != command.npos && command.find("\"pid\":42") != command.npos, "a name with quotes");
    std::string name; for (int i = 0; i < 100; ++i) name += "ż";
    const auto cut = activityCommand({"a" + name, 1}, 1, 1);
    check(json::parse(cut, 4096).has_value() && cut.find("ż…\"") != cut.npos, "a long name is cut between letters");
    check(activityCommand({"X", 1}, 1, 1).find("\"X \"") != std::string::npos, "one letter is too short for Discord");
}

void flow() {
    Discord discord;
    const Open open = [&]() -> std::unique_ptr<Channel> {
        std::lock_guard lock(discord.mutex);
        ++discord.opened; discord.news.notify_all();
        return discord.present ? std::make_unique<Fake>(discord) : nullptr;
    };
    const Presence::Pace quick{20ms, 1ms, 5ms};
    {
        Presence presence("55", open, quick);
        std::this_thread::sleep_for(60ms);
        { std::lock_guard lock(discord.mutex); check(!discord.opened, "nothing is opened before a game"); }
        presence.show(Activity{"Hades II", 100});
        check(discord.wait([&] { return discord.count("Hades II") == 1; }), "a game is shown");
        check(discord.wait([&] { return discord.said.size() >= 4; }), "the connection is looked after");
        { std::lock_guard lock(discord.mutex); check(discord.count("Hades II") == 1 && discord.opened == 1, "it is told once"); }
        presence.show(Activity{"Portal 2", 200});
        check(discord.wait([&] { return discord.count("Portal 2") == 1; }), "the next game");
        presence.show(std::nullopt);
        check(discord.wait([&] { return discord.closed == 1; }), "the end takes it away");
        { std::lock_guard lock(discord.mutex); discord.present = false; discord.said.clear(); discord.opened = 0; }
        presence.show(Activity{"Celeste", 300});
        check(discord.wait([&] { return discord.opened >= 2; }), "Discord is looked for again");
        { std::lock_guard lock(discord.mutex); discord.present = true; }
        check(discord.wait([&] { return discord.count("Celeste") == 1; }), "started later, it hears of the game");
    }
    check(discord.closed == 2, "the end of Launchme closes it");
    Discord refusing; refusing.refuses = true;
    {
        Presence presence("0", [&] { { std::lock_guard lock(refusing.mutex); ++refusing.opened; } return std::make_unique<Fake>(refusing); }, quick);
        presence.show(Activity{"Celeste", 300});
        check(refusing.wait([&] { return refusing.closed >= 2; }), "refused, it asks again");
    }
    check(!refusing.count("Celeste"), "an application Discord does not know tells nothing");
}
} // namespace

int main() {
    words();
    flow();
    if (failures) return 1;
    std::cout << "ok\n";
    return 0;
}
