#include "web_address.hpp"
#include "../i18n/i18n.hpp"

namespace web_address {
namespace {
std::wstring escaped(std::wstring_view text) {
    std::wstring result;
    for (const wchar_t c : text) {
        if (c == L'&') result += L"&amp;";
        else if (c == L'<') result += L"&lt;";
        else if (c == L'>') result += L"&gt;";
        else if (c == L'"') result += L"&quot;";
        else if (c == L'\'') result += L"&#39;";
        else result += c;
    }
    return result;
}
std::wstring hex(uint32_t colour) {
    std::wstring text = L"#000000";
    for (int i = 0; i < 6; ++i) text[static_cast<size_t>(6 - i)] = L"0123456789abcdef"[(colour >> (4 * i)) & 15];
    return text;
}
}

// Served by the launcher itself, without a server: a search field and the kept pages, which arrows and the pad go through.
std::wstring startPage(const std::vector<Bookmark>& pages, const Engine& search, uint32_t accent, bool light) {
    const std::wstring address = search.address;
    const auto query = address.find(L'?');
    const auto field = address.substr(query + 1, address.size() - query - 2);
    std::wstring html = L"<!doctype html><html lang=\"" + std::wstring(i18n::localeName()) + L"\"><meta charset=\"utf-8\"><title>" + escaped(tr(L"Przeglądarka")) + L"</title><style>"
        L":root{--accent:" + hex(accent) + (light ? L";--ground:#f4f4f5;--card:#fff;--line:#d9dade;--ink:#17181b;--soft:#5b616b" : L";--ground:#111318;--card:#1c1f26;--line:#2b2f38;--ink:#f2f3f5;--soft:#a6aebb") + L"}"
        L"*{box-sizing:border-box}html,body{height:100%;margin:0}body{background:var(--ground);color:var(--ink);font:18px 'Segoe UI',sans-serif;display:flex;flex-direction:column;align-items:center;padding:12vh 48px 48px}"
        L"form{width:min(760px,100%)}input{width:100%;height:64px;border:1px solid var(--line);border-radius:32px;padding:0 28px;background:var(--card);color:var(--ink);font:inherit;font-size:20px;outline:0}"
        L"input::placeholder{color:var(--soft)}main{display:grid;grid-template-columns:repeat(auto-fill,minmax(168px,1fr));gap:18px;width:min(1000px,100%);margin-top:56px}"
        L"a{display:flex;flex-direction:column;align-items:center;gap:14px;padding:24px 12px 20px;border:1px solid var(--line);border-radius:20px;background:var(--card);color:var(--ink);text-decoration:none;outline:0;transition:transform .16s}"
        L"b{display:grid;place-items:center;width:64px;height:64px;border-radius:18px;background:color-mix(in srgb,var(--accent) 22%,var(--card));font-size:28px;font-weight:600}"
        L"span{max-width:100%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}input:focus,a:focus,a:hover{border-color:var(--accent);box-shadow:0 0 0 2px var(--accent)}a:focus{transform:translateY(-3px)}"
        L"@media (prefers-reduced-motion:reduce){a{transition:none}a:focus{transform:none}}</style>"
        L"<form action=\"" + escaped(address.substr(0, query)) + L"\"><input name=\"" + escaped(field) + L"\" autocomplete=\"off\" aria-label=\"" + escaped(tr(L"Szukaj")) +
        L"\" placeholder=\"" + escaped(tr(L"Szukaj: ")) + search.name + L"\"></form><main>";
    for (const auto& page : pages) {
        const auto name = page.name.empty() ? site(page.url) : page.name;
        html += L"<a href=\"" + escaped(page.url) + L"\"><b>" + escaped(name.substr(0, 1)) + L"</b><span>" + escaped(name) + L"</span></a>";
    }
    // Arrows: the nearest one that way.
    html += LR"JS(</main><script>
const field = document.querySelector("input"), items = [field, ...document.querySelectorAll("a")];
addEventListener("keydown", event => {
  const way = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key];
  if (!way || (document.activeElement === field && way[0] && field.value)) return;
  event.preventDefault();
  const at = items.includes(document.activeElement) ? document.activeElement : null;
  if (!at) { (items[1] || field).focus(); return; }
  const middle = el => { const r = el.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; };
  const [x, y] = middle(at);
  let best = null, least = Infinity;
  for (const el of items) {
    if (el === at) continue;
    const [ex, ey] = middle(el), along = (ex - x) * way[0] + (ey - y) * way[1], aside = Math.abs((ex - x) * way[1]) + Math.abs((ey - y) * way[0]);
    if (along > 8 && along + aside * 2 < least) { least = along + aside * 2; best = el; }
  }
  if (best) best.focus();
});
(items[1] || field).focus();
</script></html>)JS";
    return html;
}
}
