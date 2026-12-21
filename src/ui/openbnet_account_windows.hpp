#pragma once
#include <string_view>

// The account session belongs to an isolated WebView2 profile. Only game metadata
// and an optional BattleTag cross the boundary. Never export cookies or credentials.
// Account sources follow GloriousEggroll/openbnet, crates/openbnet-account/src/site.rs.
namespace openbnet_account {
constexpr wchar_t sign_in[] = L"https://account.battle.net/oauth2/authorization/account-settings";
inline bool accountPage(std::wstring_view url) {
    constexpr std::wstring_view origin = L"https://account.battle.net/";
    if (!url.starts_with(origin)) return false;
    auto path = url.substr(origin.size());
    path = path.substr(0, path.find_first_of(L"?#"));
    return path.empty() || path == L"overview" || path == L"overview/" || path == L"games" || path == L"games/";
}

// The mandatory game list must have the expected shape. Optional sources may be
// unavailable by region. Ignore cancelled and refunded purchases.
constexpr wchar_t library[] = LR"js(
(async () => {
    if (location.origin !== "https://account.battle.net" || window.top !== window || window.__launchmeBnet) return;
    window.__launchmeBnet = true;
    const send = value => window.chrome.webview.postMessage(value);
    const get = async path => {
        const response = await fetch('/api/' + path, {mode:'same-origin', credentials:'same-origin',
            redirect:'error', cache:'no-store', signal:AbortSignal.timeout(20000), headers:{Accept:'application/json'}});
        if (!response.ok) throw Error();
        return await response.json();
    };
    const field = (value, key, depth=0) => {
        if (!value || typeof value !== 'object' || depth > 5) return;
        if (Object.hasOwn(value, key)) return value[key];
        for (const child of Object.values(value)) {
            const found = field(child, key, depth+1);
            if (found !== undefined) return found;
        }
    };
    const text = value => typeof value === 'string' ? value.trim().slice(0,160) : '';
    try {
        const accounts = field(await get('games-and-subs'), 'gameAccounts');
        if (!Array.isArray(accounts) || accounts.length > 10000) throw Error();
        const result = {kind:'openbnet-library', gameAccounts:accounts.map(g => ({
            titleId: Number(g?.titleId) || 0, name:text(g?.localizedGameName)
        })), names:[], partial:false};
        const optional = async path => {
            try { return await get(path); }
            catch { result.partial = true; return null; }
        };
        const [profile, classic, ...regions] = await Promise.all([
            optional('overview'), optional('classic-games'), ...[1,2,3].map(id => optional('transactions?regionId='+id))
        ]);
        result.battleTag = text(field(profile,'battleTag')).slice(0,48);
        const classics = field(classic, 'classicGames');
        if (Array.isArray(classics)) for (const game of classics)
            result.names.push(text(game?.localizedGameName));
        for (const region of regions) {
            const purchases = field(region, 'purchases');
            if (!Array.isArray(purchases)) continue;
            for (const item of purchases) {
                if (/refund|chargeback|cancel|revers|zwr[oó]|anulow/i.test(text(item?.status)+' '+text(item?.localizedStatus))) continue;
                result.names.push(text(item?.productTitle));
            }
        }
        result.names = [...new Set(result.names.filter(Boolean))].slice(0,5000);
        send(result);
    } catch { send({kind:'openbnet-error'}); }
})();
)js";
}
