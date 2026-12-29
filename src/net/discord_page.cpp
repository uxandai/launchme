#include "discord_page.hpp"
#include "json.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

namespace discord_page {
namespace {
constexpr size_t most_people = 200, most_chats = 12;

// One function: (operation, argument). Buttons are found by their accessible names in the languages of Launchme, then by
// their place. Nothing is kept on the page between two calls.
constexpr const wchar_t script[] = LR"JS((op, arg, call) => {
  if (location.origin !== "https://discord.com") return null;
  const all = (selector, root) => [...(root || document).querySelectorAll(selector)];
  const clean = text => (text || "").replace(/\s+/g, " ").trim().slice(0, 140);
  const label = el => clean(el.getAttribute("aria-label"));
  const usable = el => !el.matches(":disabled,[aria-disabled=true]");
  const picture = el => { const src = el && el.querySelector("img[src*='/avatars/']"); return src ? src.src.slice(0, 400) : ""; };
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
  const people = () => all("[data-list-item-id^='people'],[class*='peopleListItem']").filter((el, at, list) => list.indexOf(el) === at && !list.some(other => other !== el && other.contains(el)));
  const personId = el => (/(\d{16,20})\s*$/.exec(el.getAttribute("data-list-item-id") || "") || /\/avatars\/(\d{16,20})\//.exec(picture(el)) || [])[1] || "";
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
  case "person": {
    const row = people().find(el => personId(el) === arg);
    if (!click(row)) return false;
    if (call) startCall(20);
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
  if (ring) state.caller = clean((ring.querySelector("[class*='title'],[class*='username'],h1,h2,h3") || {}).textContent) || "Discord";
  const rows = people();
  // The friends' own page only: other tabs of it list the pending or everyone.
  if (rows.length && /^\/channels\/@me\/?$/.test(location.pathname)) state.friends = rows.slice(0, 200).map(el => {
    const name = el.querySelector("[class*='username']:not([class*='discriminator']),[class*='name_']");
    const doing = el.querySelector("[class*='activityText'],[class*='activity_']");
    const avatar = el.querySelector("[class*='avatar'][aria-label]");
    const mark = (el.querySelector("[mask*='status']") || { getAttribute: () => "" }).getAttribute("mask") || "";
    const fill = ((el.querySelector("svg rect[fill]") || { getAttribute: () => "" }).getAttribute("fill") || "").toLowerCase();
    const status = /offline|invisible/.test(mark) ? "offline" : /idle/.test(mark) || /f0b232|ca9654|ca9653/.test(fill) ? "idle" : /dnd/.test(mark) || /f23f4|d83a4/.test(fill) ? "busy" : "online";
    return { id: personId(el), name: clean(name ? name.textContent : avatar ? label(avatar).split(",")[0] : ""), activity: clean(doing && doing.textContent), avatar: picture(el), status };
  });
  const seen = new Set();
  state.chats = [];
  for (const link of all("a[href^='/channels/@me/']")) {
    const id = (/^\/channels\/@me\/(\d{16,20})$/.exec(link.getAttribute("href") || "") || [])[1];
    if (!id || seen.has(id)) continue;
    seen.add(id);
    const name = link.querySelector("[class*='name_'],[class*='overflow_']");
    const badge = (link.closest("li") || link).querySelector("[class*='numberBadge']");
    state.chats.push({ id, name: clean(name ? name.textContent : label(link)), avatar: picture(link), unread: Number((/\d+/.exec(badge ? badge.textContent : "") || [])[0] || 0) });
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
std::wstring avatar(const json::Value& value) { auto url = words(value, "avatar", 400); return picture(url) ? url : std::wstring{}; }
}

bool snowflake(std::string_view id) { return id.size() >= 16 && id.size() <= 20 && std::all_of(id.begin(), id.end(), [](char c) { return c >= '0' && c <= '9'; }); }
bool own(std::wstring_view url) { return url == L"https://discord.com" || url.starts_with(L"https://discord.com/"); }
bool picture(std::wstring_view url) { return url.starts_with(L"https://cdn.discordapp.com/") && url.find_first_of(L"\r\n\t \"") == url.npos; }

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
std::wstring openPerson(std::string_view user, bool call) { return snowflake(user) ? run(L"person", text_encoding::wide(std::string(user)), call) : std::wstring{}; }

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
    if (auto caller = words(*answer, "caller"); !caller.empty()) state.caller = std::move(caller);
    if (const auto* friends = answer->get("friends"); friends && friends->type == json::Value::Type::array) {
        state.friends.emplace();
        for (const auto& one : friends->elements) {
            if (state.friends->size() >= most_people) break;
            Person person{one.get("id") ? one.get("id")->stringOr() : std::string{}, words(one, "name"), words(one, "activity"), avatar(one)};
            if (!snowflake(person.id) || person.name.empty()) continue;
            const auto status = one.get("status") ? one.get("status")->stringOr() : std::string{};
            person.status = status == "offline" ? Status::offline : status == "idle" ? Status::idle : status == "busy" ? Status::busy : Status::online;
            state.friends->push_back(std::move(person));
        }
    }
    if (const auto* chats = answer->get("chats"); chats && chats->type == json::Value::Type::array)
        for (const auto& one : chats->elements) {
            if (state.chats.size() >= most_chats) break;
            Chat chat{one.get("id") ? one.get("id")->stringOr() : std::string{}, words(one, "name"), avatar(one), count(one, "unread")};
            if (snowflake(chat.id) && !chat.name.empty()) state.chats.push_back(std::move(chat));
        }
    return state;
}
}
