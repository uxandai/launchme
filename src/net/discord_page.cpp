#include "discord_page.hpp"
#include "json.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>

namespace discord_page {
namespace {
constexpr size_t most_chats = 12;

// One function: (operation, argument). Buttons are found by their accessible names in the languages of Launchme, then by
// their place. Nothing is kept on the page between two calls.
constexpr const wchar_t script[] = LR"JS((op, arg, call) => {
  if (location.origin !== "https://discord.com") return null;
  const all = (selector, root) => [...(root || document).querySelectorAll(selector)];
  const clean = text => (text || "").replace(/\s+/g, " ").trim().slice(0, 140);
  const label = el => clean(el.getAttribute("aria-label"));
  // A person's name alone: what stands after it in the same element (their server's tag, read out to a screen reader) is another's text.
  const person = el => {
    const walk = el ? document.createTreeWalker(el, NodeFilter.SHOW_TEXT) : null;
    while (walk && walk.nextNode())
      if (clean(walk.currentNode.data)) return clean([...walk.currentNode.parentNode.childNodes].filter(one => one.nodeType === 3).map(one => one.data).join(""));
    return "";
  };
  const usable = el => !el.matches(":disabled,[aria-disabled=true]");
  const picture = el => { const src = el && el.querySelector("img[src*='/avatars/'],img[src*='/channel-icons/'],img[src*='/icons/']"); return src ? src.src.slice(0, 400) : ""; };
  const names = {
    leave: /^(disconnect|leave (voice|call)|rozłącz|zakończ połączenie|trennen|verbindung trennen|anruf (beenden|verlassen)|se déconnecter|déconnecter|raccrocher|desconectar|desconectarse|salir de la llamada|sair da chamada)/i,
    answer: /^(join (call|video call)|answer|accept|dołącz do (połączenia|rozmowy)|odbierz|anruf (annehmen|beitreten)|annehmen|rejoindre l.appel|accepter|unirse a la llamada|aceptar|entrar na chamada|atender|aceitar)/i,
    decline: /^(dismiss|decline|reject|odrzuć|zignoruj|ablehnen|ignorer|refuser|rechazar|descartar|recusar|rejeitar)/i,
    call: /^(start voice call|rozpocznij (połączenie|rozmowę) głosow|sprachanruf (starten|beginnen)|(démarrer|commencer|lancer) un appel vocal|iniciar (una )?llamada de voz|iniciar (uma )?chamada de voz)/i
  };
  const buttons = root => all("button,[role=button]", root).filter(usable);
  const named = (what, root) => root && buttons(root).find(el => names[what].test(label(el)));
  const panel = document.querySelector("[class*='panels_']");
  // The account's switches: the microphone, then the sound.
  const switches = panel ? all("[role=switch]", panel).filter(el => !el.closest("[class*='connection_']")) : [];
  const connection = panel && panel.querySelector("[class*='connection_']");
  const leave = () => connection && (named("leave", connection) || buttons(connection.querySelector("[class*='voiceButtonsContainer']") || connection).pop());
  const ring = document.querySelector("[class*='incomingCall']");
  const click = el => { if (!el) return false; el.click(); return true; };
  const on = el => !!el && el.getAttribute("aria-checked") === "true";
  const startCall = tries => {
    const bar = document.querySelector("section[class*='title_'],[class*='toolbar_']");
    const found = named("call", document);
    if (found && bar) { found.click(); return; }
    if (tries > 0) setTimeout(() => startCall(tries - 1), 250);
  };
  const serverItem = id => document.querySelector("[data-list-item-id='guildsnav___" + id + "']");
  switch (op) {
  case "microphone": return click(switches[0]);
  case "sound": return click(switches[1]);
  case "leave": return click(leave());
  case "answer": return click(named("answer", ring));
  case "decline": return click(named("decline", ring));
  case "chat": {
    const link = document.querySelector("a[href='/channels/@me/" + arg + "']");
    if (!click(link)) return false;
    if (call) startCall(20);
    return true;
  }
  case "channel": {
    const path = "/channels/" + arg, server = arg.split("/")[0];
    const there = () => document.querySelector("a[href='" + path + "']");
    if (location.pathname === path || click(there())) return true;
    // Its server first, then the channel in it; one in a closed folder or category by its address, without loading the page anew.
    click(serverItem(server));
    const wait = tries => {
      if (location.pathname === path || click(there())) return;
      if (tries > 0) { setTimeout(() => wait(tries - 1), 100); return; }
      history.pushState({}, "", path);
      dispatchEvent(new PopStateEvent("popstate", { state: {} }));
    };
    wait(20);
    return true;
  }
  }
  const signedOut = /^\/(login|register)/.test(location.pathname);
  const state = { page: signedOut ? "login" : panel ? "app" : buttons().some(el => el.offsetParent) ? "asking" : "loading", unread: Number((/^\((\d+)\)/.exec(document.title) || [])[1] || 0) };
  if (state.page !== "app") return state;
  state.muted = on(switches[0]);
  state.deafened = on(switches[1]);
  if (connection) {
    const place = connection.querySelector("a[href^='/channels/']");
    state.voice = { channel: clean(place && place.textContent) };
  }
  if (ring) state.caller = person(ring.querySelector("[class*='title'],[class*='username'],h1,h2,h3")) || "Discord";
  const open = /^\/channels\/(\d{16,20})\/(\d{16,20})/.exec(location.pathname);
  if (open) { // A server's channel: its name from the list beside it, else from the title "Discord | #general | Server".
    const parts = document.title.split(" | "), item = serverItem(open[1]);
    const link = document.querySelector("a[href='/channels/" + open[1] + "/" + open[2] + "']");
    const name = link && link.querySelector("[class*='name_']");
    state.here = { server: open[1], id: open[2], name: clean(name ? name.textContent : parts.length > 2 ? parts[1].replace(/^#/, "") : ""),
      place: clean(parts.length > 2 ? parts[parts.length - 1] : item ? label(item) : ""), icon: picture(item && (item.closest("[class*='listItem']") || item)) };
  }
  const seen = new Set();
  state.chats = [];
  for (const link of all("a[href^='/channels/@me/']")) {
    const id = (/^\/channels\/@me\/(\d{16,20})$/.exec(link.getAttribute("href") || "") || [])[1];
    if (!id || seen.has(id)) continue;
    seen.add(id);
    const name = link.querySelector("[class*='name_'],[class*='overflow_']");
    const badge = (link.closest("li") || link).querySelector("[class*='numberBadge']");
    state.chats.push({ id, name: person(name) || label(link), avatar: picture(link), line: clean((link.querySelector("[class*='subText'],[class*='activityText']") || {}).textContent), unread: Number((/\d+/.exec(badge ? badge.textContent : "") || [])[0] || 0) });
    if (state.chats.length >= 12) break;
  }
  return state;
})JS";

std::wstring run(const wchar_t* operation, std::wstring_view argument = {}, bool call = false) {
    std::wstring text = L"(";
    text += script;
    text += L")(\""; text += operation; text += L"\",\""; text += argument; text += call ? L"\",true)" : L"\",false)";
    return text;
}
std::wstring words(const json::Value& value, const char* key, size_t most = 140) {
    const auto* found = value.get(key);
    auto text = found && found->type == json::Value::Type::string ? text_encoding::wideLenient(found->text) : std::wstring{};
    if (text.size() > most) text.resize(most);
    return text;
}
bool flag(const json::Value& value, const char* key) { const auto* found = value.get(key); return found && found->type == json::Value::Type::boolean && found->flag; }
int count(const json::Value& value, const char* key) { const auto* found = value.get(key); return found ? std::clamp(found->intOr(), 0, 9999) : 0; }
// "Kim Server Tag: ABC", as a link's accessible name has it: only "Kim".
std::wstring withoutTag(std::wstring name) {
    static constexpr std::wstring_view tags[]{L"tag serwera", L"server tag", L"server-tag", L"servertag", L"tag de serveur", L"tag du serveur", L"etiqueta de servidor", L"etiqueta del servidor", L"tag de servidor", L"tag do servidor"};
    const auto lower = unicode_text::lower(name);
    if (lower.size() != name.size()) return name;
    for (const auto tag : tags) {
        const auto at = lower.rfind(tag);
        if (at == lower.npos || !at) continue;
        const auto after = lower.find_first_not_of(L" \u00a0\u202f", at + tag.size());
        if (after == lower.npos || lower[after] != L':') continue;
        const auto end = name.find_last_not_of(L" \u00a0,(", at - 1);
        if (end != name.npos) name.resize(end + 1);
        break;
    }
    return name;
}
std::wstring avatar(const json::Value& value, const char* key) { auto url = words(value, key, 400); return picture(url) ? url : std::wstring{}; }
}

bool own(std::wstring_view url) { return url == L"https://discord.com" || url.starts_with(L"https://discord.com/"); }
std::wstring thumbnail(std::wstring_view url) {
    if (!picture(url)) return {};
    std::wstring plain(url.substr(0, url.find_first_of(L"?#")));
    if (const auto dot = plain.rfind(L'.'); dot != plain.npos && dot > plain.rfind(L'/')) plain.resize(dot);
    return plain + L".png?size=128";
}

std::wstring read() { return run(L"read"); }
std::wstring press(Press what) {
    switch (what) {
    case Press::microphone: return run(L"microphone");
    case Press::sound: return run(L"sound");
    case Press::leave: return run(L"leave");
    case Press::answer: return run(L"answer");
    default: return run(L"decline");
    }
}
std::wstring openChat(std::string_view channel, bool call) { return snowflake(channel) ? run(L"chat", text_encoding::wide(std::string(channel)), call) : std::wstring{}; }
std::wstring openChannel(std::string_view server, std::string_view channel) {
    return snowflake(server) && snowflake(channel) ? run(L"channel", text_encoding::wide(std::string(server) + '/' + std::string(channel))) : std::wstring{};
}

std::optional<State> parse(std::string_view source) {
    const auto answer = json::parse(source);
    if (!answer || answer->type != json::Value::Type::object || !answer->get("page")) return {};
    State state;
    const auto page = answer->get("page")->stringOr();
    state.page = page == "app" ? Page::app : page == "login" ? Page::login : page == "asking" ? Page::asking : Page::loading;
    state.unread = count(*answer, "unread");
    if (state.page != Page::app) return state;
    state.muted = flag(*answer, "muted"); state.deafened = flag(*answer, "deafened");
    if (const auto* voice = answer->get("voice"); voice && voice->type == json::Value::Type::object) state.voice = Voice{words(*voice, "channel")};
    if (auto caller = withoutTag(words(*answer, "caller")); !caller.empty()) state.caller = std::move(caller);
    if (const auto* here = answer->get("here"); here && here->type == json::Value::Type::object) {
        Channel channel{here->get("server") ? here->get("server")->stringOr() : std::string{}, here->get("id") ? here->get("id")->stringOr() : std::string{},
                        words(*here, "name"), words(*here, "place"), avatar(*here, "icon")};
        if (snowflake(channel.server) && snowflake(channel.id) && !channel.name.empty()) state.here = std::move(channel);
    }
    if (const auto* chats = answer->get("chats"); chats && chats->type == json::Value::Type::array)
        for (const auto& one : chats->elements) {
            if (state.chats.size() >= most_chats) break;
            Chat chat{one.get("id") ? one.get("id")->stringOr() : std::string{}, withoutTag(words(one, "name")), avatar(one, "avatar"), words(one, "line"), count(one, "unread")};
            if (snowflake(chat.id) && !chat.name.empty()) state.chats.push_back(std::move(chat));
        }
    return state;
}
}
