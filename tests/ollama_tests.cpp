// The Ollama side of the assistant and answers that arrive piece by piece: what a server has and
// holds in memory, which model to offer, a download's progress, and each provider's stream added up
// to the one answer the same request gives without streaming.
// `ollama_tests --live <address> <model>…`: a real conversation with a server, timed (not in ctest).
#include "../src/net/companion_person.hpp"
#include "../src/net/companion_providers.hpp"
#include "../src/net/companion_stream.hpp"
#include "../src/net/companion_tools.hpp"
#include "../src/net/json.hpp"
#include "../src/net/ollama.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/platform/unicode_text.hpp"
#include "companion_fixture.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>

using namespace companion;

namespace {
HttpResponse respond(std::string_view body, uint32_t status = 200) { return {status, {body.begin(), body.end()}}; }
bool has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

int servers() {
    const auto models = ollama::readModels(respond(R"({"models":[
        {"name":"nomic-embed-text:latest","size":274302450,"capabilities":["embedding"]},
        {"name":"gemma4:e2b-it-qat","size":4340000000,"capabilities":["completion","vision","tools","thinking"]},
        {"name":"old-model:7b","size":4000000000},{"name":"qwen3:8b"},{"name":"mxbai-embed-large"},{"name":"glm-9:cloud","capabilities":["completion","tools"]}]})"));
    if (models.size() != 6 || models[0].chat || !models[1].tools || !models[1].thinks || !models[2].chat || models[2].thinks || !models[3].thinks || models[4].chat || !models[5].cloud) return 1;
    // No name given: an offered model before others, never one that cannot chat.
    if (ollama::pick(models) != "gemma4:e2b-it-qat" || ollama::pick({models[0], models[2]}) != "old-model:7b" || !ollama::pick({models[0]}).empty()) return 2;
    const auto loaded = ollama::readLoaded(respond(R"({"models":[{"name":"gemma4:e2b-it-qat","size":5200000000,"size_vram":4100000000}]})"));
    if (loaded.size() != 1 || loaded[0].bytes != 5200000000ull || loaded[0].vram != 4100000000ull) return 3;
    if (!ollama::sameModel("qwen3", "qwen3:latest") || !ollama::sameModel("Gemma4:E2B", "gemma4:e2b") || ollama::sameModel("qwen3", "qwen3:8b") || ollama::sameModel("", "")) return 4;
    if (!ollama::here(L"http://127.0.0.1:11434/") || !ollama::here(L"http://localhost:11434/") || !ollama::here(L"http://[::1]:11434/") ||
        ollama::here(L"http://192.168.1.5:11434/") || ollama::here(L"https://ollama.com/") || ollama::here(L"")) return 5;
    // Out of memory and back: keep_alive 0, then the usual time.
    Connection connection;
    connection.provider = Provider::ollama; connection.host = L"http://127.0.0.1:11434/"; connection.token.clear();
    std::vector<std::pair<std::wstring, std::string>> seen;
    const Post post = [&](const std::wstring& url, const std::wstring&, const std::string& body) { seen.emplace_back(url, body); return respond("{}"); };
    if (!ollama::release(connection, "gemma4:e2b", post) || !ollama::load(connection, "gemma4:e2b", post) || ollama::release(connection, "", post) || seen.size() != 2 ||
        seen[0].first != L"http://127.0.0.1:11434/api/generate" || !has(seen[0].second, "\"keep_alive\":0") || !has(seen[1].second, "\"keep_alive\":\"30m\"")) return 6;
    const auto server = ollama::look(connection, [](const std::wstring& url, const std::wstring&, const std::string&) {
        return url.ends_with(L"api/tags") ? respond(R"({"models":[{"name":"qwen3:latest"}]})") : respond(R"({"models":[{"name":"qwen3:latest","size":10,"size_vram":10}]})"); });
    if (!server.answered || !server.find("qwen3") || !server.inMemory("qwen3") || server.find("qwen3:8b")) return 7;
    if (ollama::look(connection, [](const std::wstring&, const std::wstring&, const std::string&) { return HttpResponse{}; }).answered) return 8;
    return 0;
}

int choices() {
    const auto& list = ollama::offers();
    if (list.size() < 4) return 20;
    for (size_t i = 1; i < list.size(); ++i) if (list[i].vram_mb <= list[i - 1].vram_mb || list[i].gb <= list[i - 1].gb) return 21;
    const auto name = [](uint32_t ram, uint32_t vram, bool shared = false) { return std::string(ollama::recommended({ram, vram, shared}).name); };
    if (name(8192, 0) != list.front().name || name(16384, 4096) != "ministral-3:3b" || name(16384, 6144) != "gemma4:e2b-it-qat" || name(32768, 8192) != "gemma4:e4b-it-qat" ||
        name(32768, 12288) != "gemma4:12b-it-qat" || name(65536, 24576) != "gemma4:26b-a4b-it-qat") return 22;
    // One memory for both: a 16 GB Mac keeps room for the system and the game.
    if (name(16384, 8192, true) != "gemma4:e4b-it-qat" || name(8192, 4096, true) != "ministral-3:3b") return 23;
    if (ollama::fit(list.back(), {16384, 8192}) != ollama::Fit::heavy || ollama::fit(list[3], {16384, 6144}) != ollama::Fit::tight) return 24;
    return 0;
}

int pulls() {
    ollama::PullReader reader;
    reader.feed("{\"status\":\"pulling manifest\"}\n{\"status\":\"pulling aa\",\"digest\":\"sha256:aa\",\"total\":1000,\"comp");
    auto progress = reader.feed("leted\":400}\n{\"status\":\"pulling bb\",\"digest\":\"sha256:bb\",\"total\":200}\n");
    if (progress.done != 400 || progress.total != 1200 || progress.finished) return 40;
    // Never backwards: a layer told again from its start (a resumed part) keeps what it had.
    progress = reader.feed("{\"digest\":\"sha256:aa\",\"total\":1000,\"completed\":10}\n{\"digest\":\"sha256:bb\",\"total\":200,\"completed\":200}\n");
    if (progress.done != 600) return 41;
    progress = reader.feed("{\"status\":\"success\"}\n");
    if (!progress.finished || progress.done != 1200 || !reader.finish().error.empty()) return 42;
    ollama::PullReader failed;
    if (failed.feed("{\"error\":\"pull model manifest: file does not exist\"}\n").error.find("manifest") == std::string::npos) return 43;
    ollama::PullReader cut;
    cut.feed("{\"digest\":\"sha256:aa\",\"total\":1000,\"completed\":400}\n");
    if (cut.finish().error.empty()) return 44; // The server went away.
    return 0;
}

// `body` fed three bytes at a time: the words in order, and the answer they add up to.
std::pair<std::wstring, HttpResponse> streamed(Dialect dialect, std::string_view body) {
    wire::StreamReader reader(dialect);
    std::wstring words;
    for (size_t at = 0; at < body.size(); at += 3) words += reader.feed(body.substr(at, 3));
    words += reader.finish();
    return {words, respond(reader.whole())};
}

int streams() {
    // Ollama: JSON lines; the last one carries the counters.
    auto [words, whole] = streamed(Dialect::ollama, "{\"message\":{\"role\":\"assistant\",\"content\":\"[smile]Hej\"},\"done\":false}\n"
        "{\"message\":{\"role\":\"assistant\",\"content\":\", zagraj w [[Hades]]!\"},\"done\":false}\n"
        "{\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"stop\",\"prompt_eval_count\":300,\"eval_count\":20,\"eval_duration\":500000000,\"load_duration\":2000000000}\n");
    auto reply = wire::reply(Dialect::ollama, whole);
    Trace::Call call;
    readUsage(whole, call);
    if (words != L"[smile]Hej, zagraj w [[Hades]]!" || !reply.ok || reply.text != L"Hej, zagraj w Hades!" || call.prompt_tokens != 300 || call.output_tokens != 20 ||
        call.load_ms != 2000 || call.speed < 39 || call.speed > 41) return 60;
    std::tie(words, whole) = streamed(Dialect::ollama, "{\"message\":{\"content\":\"\",\"tool_calls\":[{\"function\":{\"name\":\"plan_grania\",\"arguments\":{\"minuty\":30}}}]},\"done\":false}\n{\"message\":{\"content\":\"\"},\"done\":true}");
    auto calls = wire::calls(Dialect::ollama, whole);
    if (!words.empty() || !calls || calls->calls.size() != 1 || calls->calls[0].args.get("minuty")->intOr() != 30) return 61;

    // Claude: thinking (kept with its signature for the way back), words, a call whose input comes in pieces.
    const std::string claude =
        "event: message_start\ndata: {\"type\":\"message_start\",\"message\":{\"id\":\"msg_1\",\"type\":\"message\",\"role\":\"assistant\",\"content\":[],\"stop_reason\":null,\"usage\":{\"input_tokens\":25,\"cache_read_input_tokens\":4000,\"output_tokens\":1}}}\n\n"
        "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"signature_delta\",\"signature\":\"EqQB\"}}\n\n"
        "event: ping\ndata: {\"type\": \"ping\"}\n\n"
        "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"Spraw\"}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"dzam.\"}}\n\n"
        "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_1\",\"name\":\"plan_grania\",\"input\":{}}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"minuty\\\":\"}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\" 45}\"}}\n\n"
        "event: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\",\"stop_sequence\":null},\"usage\":{\"output_tokens\":89}}\n\n"
        "event: message_stop\ndata: {\"type\":\"message_stop\"}\n\n";
    std::tie(words, whole) = streamed(Dialect::claude, claude);
    calls = wire::calls(Dialect::claude, whole);
    call = {};
    readUsage(whole, call);
    if (words != L"Sprawdzam." || !calls || calls->calls.size() != 1 || calls->calls[0].id != "toolu_1" || calls->calls[0].args.get("minuty")->intOr() != 45 ||
        !has(calls->content, "\"signature\":\"EqQB\"") || !has(calls->content, "Sprawdzam.") || call.output_tokens != 89 || call.prompt_tokens != 4025 || call.cached_tokens != 4000) return 62;

    // Grok (Responses API): words as deltas, the whole response last.
    std::tie(words, whole) = streamed(Dialect::responses,
        "event: response.output_text.delta\ndata: {\"type\":\"response.output_text.delta\",\"delta\":\"Cześć\"}\n\n"
        "event: response.output_text.delta\ndata: {\"type\":\"response.output_text.delta\",\"delta\":\"!\"}\n\n"
        "event: response.completed\ndata: {\"type\":\"response.completed\",\"response\":{\"status\":\"completed\",\"output\":[{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":\"Cześć!\"}]}]}}\n\n");
    reply = wire::reply(Dialect::responses, whole);
    if (words != L"Cześć!" || !reply.ok || reply.text != L"Cześć!") return 63;

    // An error inside a stream that began well is a failed answer with its reason, not an empty one.
    Connection connection;
    connection.provider = Provider::ollama; connection.host = L"http://127.0.0.1:18434/"; connection.token.clear(); connection.model = "gemma4:e2b";
    const Post tags = [](const std::wstring&, const std::wstring&, const std::string&) { return respond(R"({"models":[{"name":"gemma4:e2b","capabilities":["completion","thinking"]}]})"); };
    std::string sent;
    Stream stream;
    std::wstring heard;
    stream.text = [&](std::wstring_view text) { heard += text; };
    stream.transport = [&](const std::wstring&, const std::wstring&, const std::string& body, const Stream::Piece& piece) {
        sent = body;
        piece("{\"error\":\"model runner has unexpectedly stopped\"}\n");
        return respond("x");
    };
    Tools tools;
    tools.declarations = tools::briefDeclarations();
    tools.run = [](const std::string&, const json::Value&) { return json::object(); };
    reply = ask(connection, L"sys", {{true, L"hej"}}, tags, 300, 1.0f, &tools, nullptr, &stream);
    if (reply.ok || reply.error.find(L"runner") == std::wstring::npos) return 64;
    // The request itself: streamed, no thinking, room for the talk, the model kept loaded; no tools, as this model has none.
    if (!has(sent, "\"stream\":true") || !has(sent, "\"think\":false") || !has(sent, "\"num_ctx\":4096") || !has(sent, "\"keep_alive\":\"30m\"") || has(sent, "\"tools\"")) return 65;
    // A server that says it does not know "think": asked again without it, once.
    int asked = 0;
    stream.transport = [&](const std::wstring&, const std::wstring&, const std::string& body, const Stream::Piece& piece) {
        ++asked;
        if (has(body, "\"think\"")) return respond(R"({"error":"\"gemma4:e2b\" does not support thinking"})", 400);
        piece("{\"message\":{\"content\":\"[smile]Hej!\\n<ocena>{\\\"v\\\":0.5}</ocena>\"},\"done\":true,\"done_reason\":\"stop\"}\n");
        return respond("x");
    };
    heard.clear();
    reply = ask(connection, L"sys", {{true, L"hej"}}, tags, 300, 1.0f, nullptr, nullptr, &stream);
    if (!reply.ok || asked != 2 || reply.text != L"Hej!" || reply.appraisal != L"{\"v\":0.5}") return 66;
    // Her notes come after her words: every word of them shows the moment the notes begin.
    if (speakablePrefix(L"[smile]Hej, jak tam?\n<ocena>{\"v\"") != 20 || completeSentences(L"[smile]Hej, jak tam?\n<ocena>{\"v\":0.") != L"[smile]Hej, jak tam?" ||
        speakablePrefix(L"<think>Hmm, co by tu") != 0) return 67;
    // A long talk asks for a larger window, and the size never goes back (that would load the model again).
    if (wire::contextFor("m", 1000, 300) != 4096 || wire::contextFor("m", 18000, 500) != 8192 || wire::contextFor("m", 1000, 300) != 8192 || wire::contextFor("m", 900000, 300) != 32768) return 68;
    return 0;
}

int prompts() {
    PromptExtras extras;
    extras.inner = true; extras.tools = true; extras.today = {2026, 12, 24, 30}; extras.person = {Gender::male, L"Adam"};
    extras.memory = L"\nNotatki: lubi gry logiczne.";
    std::vector<GameFact> games;
    for (int i = 0; i < 200; ++i) {
        GameFact game;
        game.title = L"Gra numer " + std::to_wstring(i); game.key = "steam:" + std::to_string(i); game.store = L"Steam"; game.installed = i < 30;
        game.last_played = i < 20 ? 1760000000 - i * 90000 : 0; game.minutes = i < 20 ? 600 : 0;
        games.push_back(game);
    }
    const auto library = digest(games, 7);
    for (const bool english : {false, true})
        for (int persona = 0; persona < persona_count; ++persona) {
            const auto brief = briefPrompt(static_cast<Persona>(persona), companion_fixture::hana, library, english, 1766600000, 4, 20, extras);
            const auto full = systemPrompt(static_cast<Persona>(persona), companion_fixture::hana, library, english, 1766600000, 4, 20, extras);
            if (brief.size() > 3600 || brief.size() * 4 > full.size()) { std::cerr << brief.size() << " of " << full.size() << '\n'; return 80; }
            if (brief.find(L"[[Gra numer 0]]") == brief.npos || brief.find(L"Adam") == brief.npos || brief.find(L"<ocena>") == brief.npos || brief.find(L"logiczne") == brief.npos) return 81;
            // What stays the same from message to message comes first, for the provider's cache.
            for (const auto* prompt : {&brief, &full}) {
                const auto mark = prompt->find(changing_mark);
                if (mark == prompt->npos || prompt->find(changing_mark, mark + 1) != prompt->npos || prompt->find(L"20:30") < mark) return 82;
            }
            extras.today.minute = 31;
            const auto later = systemPrompt(static_cast<Persona>(persona), companion_fixture::hana, library, english, 1766600060, 4, 20, extras);
            extras.today.minute = 30;
            const auto mark = full.find(changing_mark);
            if (later.substr(0, mark) != full.substr(0, mark)) return 83;
        }
    const auto declared = json::parse(tools::briefDeclarations());
    if (!declared || declared->elements.size() != 2 || tools::briefDeclarations().size() * 4 > tools::declarations(tools::Features{true, true, true, true}).size()) return 84;
    return 0;
}

// A real server: two turns with each model, the short prompt or the whole one, as the chat asks.
int live(int count, char** values) {
    const auto address = normalizeServer(text_encoding::wideLenient(values[0]));
    std::vector<GameFact> games;
    static constexpr std::pair<const wchar_t*, int> known[]{{L"Hades", 2400}, {L"Stardew Valley", 7200}, {L"Hollow Knight", 180}, {L"Celeste", 0}, {L"Portal 2", 0}, {L"Disco Elysium", 0},
        {L"Slay the Spire", 0}, {L"Subnautica", 0}, {L"Inside", 0}, {L"Alan Wake", 0}};
    for (const auto& [title, minutes] : known) {
        GameFact game;
        game.title = title; game.key = "steam:" + std::to_string(games.size() + 1); game.store = L"Steam"; game.installed = games.size() < 7;
        game.last_played = minutes ? 1766500000 - games.size() * 90000 : 0; game.minutes = static_cast<uint32_t>(minutes);
        games.push_back(game);
    }
    const auto library = digest(games, 7);
    for (int i = 1; i < count; ++i)
        for (const bool brief : {true, false}) {
            Connection connection;
            connection.provider = Provider::ollama; connection.host = address; connection.token.clear(); connection.model = values[i];
            PromptExtras extras;
            extras.inner = extras.tools = true; extras.today = {2026, 12, 24, 30}; extras.person = {Gender::male, L"Adam"}; extras.bond.level = 12;
            const auto system = brief ? briefPrompt(Persona::tsundere, companion_fixture::rin, library, false, 1766600000, 4, 20, extras)
                                      : systemPrompt(Persona::tsundere, companion_fixture::rin, library, false, 1766600000, 4, 20, extras);
            Tools tools;
            tools.declarations = brief ? tools::briefDeclarations() : tools::declarations(tools::Features{true, true, true, true, false, true, true, true, true, true});
            tools.rounds = brief ? 1 : 3;
            tools.run = [](const std::string& name, const json::Value& args) {
                std::printf("    (%s %s)\n", name.c_str(), json::serialize(args).c_str());
                return *json::parse(R"({"games":[{"title":"Inside","genres":["Adventure"],"main_story_hours":3.5},{"title":"Portal 2","genres":["Puzzle"],"main_story_hours":8.5}]})");
            };
            std::vector<Turn> turns;
            for (const auto* question : {L"Hej, wróciłem zmęczony z pracy. W co mam dziś zagrać?", L"A coś krótszego, na pół godziny?", L"Ile mam horrorów?"}) {
                turns.push_back({true, question});
                Trace trace;
                Stream stream;
                std::wstring heard;
                const auto begun = std::chrono::steady_clock::now();
                double shown = 0, said = 0;
                const auto since = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(); };
                stream.transport = postStream;
                stream.text = [&](std::wstring_view text) {
                    heard += text;
                    if (!shown && speakablePrefix(heard)) shown = since();
                    if (!said && heard.find(L"<ocena>") != heard.npos) said = since();
                };
                stream.restart = [&] { heard.clear(); };
                const auto reply = ask(connection, system, turns, post, brief ? 260 : 900, 1.0f, &tools, &trace, &stream);
                int in = 0, out = 0; float speed = 0; uint32_t load = 0;
                for (const auto& call : trace.calls) { in += call.prompt_tokens; out += call.output_tokens; speed = std::max(speed, call.speed); load += call.load_ms; }
                std::printf("%s | %s | widać po %.1f s, słowa do %.1f s, całość %.1f s | %d > %d tok., %.0f tok./s, ładowanie %.1f s\n    %s\n    ocena: %s\n", values[i], brief ? "krótki" : "pełny", shown,
                            said ? said : since(), since(), in, out, speed, load / 1000.0, text_encoding::utf8Lenient(reply.ok ? reply.raw : L"BŁĄD " + reply.error).c_str(), text_encoding::utf8Lenient(reply.appraisal).c_str());
                std::fflush(stdout);
                turns.push_back({false, reply.full});
            }
        }
    return 0;
}
}

int main(int argc, char** argv) {
    unicode_text::useUnicodeCase(); // As main() does.
    const companion_fixture::Cast cast;
    // --pull <address> <model>: a real download, then freeing and loading what is there (by hand, never in CI).
    if (argc == 4 && std::string_view(argv[1]) == "--pull") {
        companion::Connection connection;
        connection.provider = companion::Provider::ollama;
        connection.host = companion::normalizeServer(text_encoding::wideLenient(argv[2]));
        ollama::PullReader reader;
        int pieces = 0;
        const auto answer = ollama::postPull(connection.host + L"api/pull", connection.headers(), ollama::pullBody(argv[3]), [&](std::string_view bytes) {
            const auto& now = reader.feed(bytes);
            if (++pieces % 20 == 1) std::cout << now.done / 1000000 << " / " << now.total / 1000000 << " MB\n";
        });
        const auto& end = reader.finish();
        std::cout << "HTTP " << answer.status << ", pieces " << pieces << ", finished " << end.finished << ", error \"" << end.error << "\"\n";
        const auto server = ollama::look(connection, companion::post);
        std::cout << "installed: " << (server.find(argv[3]) != nullptr) << '\n';
        return end.finished ? 0 : 1;
    }
    if (argc > 3 && std::string_view(argv[1]) == "--live") return live(argc - 2, argv + 2);
    int code = servers();
    if (!code) code = choices();
    if (!code) code = pulls();
    if (!code) code = streams();
    if (!code) code = prompts();
    if (code) std::cerr << "Ollama test failed at checkpoint " << code << '\n';
    else std::cout << "Ollama: done\n";
    return code;
}
