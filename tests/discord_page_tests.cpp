// What Launchme reads from Discord's page and what its browser makes of a typed address: no page, no network.
#include "../src/net/discord_page.hpp"
#include "../src/net/web_address.hpp"

#include <iostream>

namespace {
int failures = 0;
void check(bool fine, const char* what) { if (!fine) { std::cerr << "failed: " << what << '\n'; ++failures; } }

void readings() {
    using namespace discord_page;
    check(!parse("") && !parse("null") && !parse("[]") && !parse("{}") && !parse("{\"page\":"), "not an answer");
    const auto login = parse(R"({"page":"login","unread":0})");
    check(login && login->page == Page::login && !login->voice && !login->here, "signed out");
    check(parse(R"({"page":"something new"})")->page == Page::loading, "an unknown page");
    check(parse(R"({"page":"asking"})")->page == Page::asking, "a question over the page");
    const auto app = parse(R"JSON({"page":"app","unread":3,"muted":true,"deafened":false,"voice":{"channel":"General / Our server"},"caller":"Ola",
        "here":{"server":"300000000000000001","id":"400000000000000001","name":"general","place":"Our server","icon":"https://cdn.discordapp.com/icons/300000000000000001/i.webp?size=96"},
        "chats":[{"id":"200000000000000001","name":"Raid night","avatar":"https://cdn.discordapp.com/avatars/100000000000000001/a.webp","line":"Hades II","unread":2},
                 {"id":"200000000000000002","name":"Kim","avatar":"https://elsewhere.example/a.png"},{"id":"\"];alert(1)","name":"bad","unread":1}]})JSON");
    check(app && app->page == Page::app && app->unread == 3 && app->muted && !app->deafened, "the account's switches");
    check(app && app->voice && app->voice->channel == L"General / Our server" && app->caller == L"Ola", "the call");
    check(app && app->here && *app->here == Channel{"300000000000000001", "400000000000000001", L"general", L"Our server", L"https://cdn.discordapp.com/icons/300000000000000001/i.webp?size=96"}, "a server's channel");
    for (const auto& [text, name] : {std::pair{"_kim Tag serwera: ABC", L"_kim"}, {"_kimServer Tag: ABC", L"_kim"}, {"Kim Tag du serveur\u00a0: ABC", L"Kim"}, {"Tag serwera: ABC", L"Tag serwera: ABC"}, {"Server tag fans", L"Server tag fans"}}) {
        const auto tagged = parse(std::string(R"({"page":"app","chats":[{"id":"200000000000000001","name":")") + text + "\"}]}");
        check(tagged && tagged->chats.size() == 1 && tagged->chats[0].name == name, "a name without the server's tag");
    }
    check(!parse(R"({"page":"app","here":{"server":"3","id":"400000000000000001","name":"general"}})")->here && !parse(R"({"page":"app","here":{"server":"300000000000000001","id":"400000000000000001","name":""}})")->here, "a channel without a name or an id");
    check(app && app->chats.size() == 2 && app->chats[0].unread == 2 && app->chats[0].line == L"Hades II" && !app->chats[0].avatar.empty(), "a conversation");
    check(app && app->chats.size() == 2 && app->chats[1].avatar.empty(), "a picture from elsewhere is not taken");
    check(thumbnail(L"https://cdn.discordapp.com/icons/3/i.webp?size=96") == L"https://cdn.discordapp.com/icons/3/i.png?size=128" && thumbnail(L"https://elsewhere.example/a.png").empty() &&
          thumbnail(L"https://cdn.discordapp.com/embed/avatars/1.png") == L"https://cdn.discordapp.com/embed/avatars/1.png?size=128", "a picture's address");
    check(parse(R"({"page":"app","unread":-5})")->unread == 0 && parse(R"({"page":"app","unread":99999999})")->unread == 9999, "a count in its bounds");
}

void scripts() {
    using namespace discord_page;
    check(openChat("abc").empty() && openChat("1\"),alert(1)//").empty() && openChannel("300000000000000001", "x").empty() && openChannel("", "400000000000000001").empty(), "only an id gets into a script");
    check(openChat("200000000000000001").ends_with(L"(\"chat\",\"200000000000000001\",false)"), "opening a conversation");
    check(openChannel("300000000000000001", "400000000000000001").ends_with(L"(\"channel\",\"300000000000000001/400000000000000001\",false)"), "opening a channel");
    check(press(Press::leave).ends_with(L"(\"leave\",\"\",false)") && read().ends_with(L"(\"read\",\"\",false)"), "the buttons");
    // What must never be there: the account's token and the client's own code.
    for (const auto* word : {L"localStorage", L"token", L"webpack", L"fetch(", L"XMLHttpRequest", L"indexedDB", L"cookie"}) check(read().find(word) == std::wstring::npos, "only the page itself is read");
    check(own(L"https://discord.com/channels/@me") && own(L"https://discord.com") && !own(L"https://discord.com.example.org/") && !own(L"http://discord.com/") &&
          !own(L"https://discord.com:8443/") && !own(L"https://discord.com@example.org/"), "Discord's own address");
}

void addresses() {
    using namespace web_address;
    const auto& search = engine("google");
    const auto is = [&](const wchar_t* typed, const wchar_t* expected) { check(resolve(typed, search) == expected, "a typed address"); };
    is(L"", L""); is(L"   ", L"");
    is(L"example.org", L"https://example.org");
    is(L"  example.org/a?b=c ", L"https://example.org/a?b=c");
    is(L"HTTP://Example.org", L"HTTP://Example.org");
    is(L"localhost:8080", L"http://localhost:8080");
    is(L"192.168.1.10/admin", L"http://192.168.1.10/admin");
    is(L"hades 2", L"https://www.google.com/search?q=hades%202");
    is(L"hades", L"https://www.google.com/search?q=hades");
    is(L"javascript:alert(1)", L"https://www.google.com/search?q=javascript%3Aalert%281%29");
    is(L"file:///C:/Windows", L"https://www.google.com/search?q=file%3A%2F%2F%2FC%3A%2FWindows");
    check(resolve(L"a b", engine("duckduckgo")).starts_with(L"https://duckduckgo.com/"), "the chosen engine");
    check(std::string_view(engine("no such").id) == "google", "an unknown engine");
    check(site(L"https://www.example.org/a") == L"example.org" && site(L"https://example.org?a") == L"example.org", "the site's name");
    const auto page = startPage({{L"https://example.org/?a=1&b=\"2\"", L"<b>Bold</b>"}}, search, 0x3366cc, false);
    check(page.find(L"<b>Bold") == page.npos && page.find(L"&lt;b&gt;Bold") != page.npos && page.find(L"b=&quot;2&quot;") != page.npos, "a bookmark's name is only text");
    check(page.find(L"#3366cc") != page.npos && page.find(L"name=\"q\"") != page.npos && page.find(L"action=\"https://www.google.com/search\"") != page.npos, "the start page");
    check(startPage({}, engine("startpage"), 0, true).find(L"name=\"query\"") != std::wstring::npos, "another engine's field");
}
}

int main() {
    readings(); scripts(); addresses();
    if (!failures) std::cout << "discord page and web addresses: ok\n";
    return failures ? 1 : 0;
}
