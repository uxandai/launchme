#pragma once

// Steam's own collection and privacy methods perform mutations and schedule CloudConfigStore/server updates.
// No filesystem edits, injected persistent handlers, or credentials.
inline constexpr char steam_library_bridge[] = R"STEAM_BRIDGE(
async function(request) {
  const fail = error => ({ok:false,error});
  const app = window.App, store = window.collectionStore, apps = window.appStore;
  const identity = () => String(app?.GetCurrentUser?.()?.strSteamID || '');
  if (!app?.GetServicesInitialized?.() || !app.BHasCurrentUser?.() || apps?.m_bIsInitialized !== true ||
      !store?.collectionsFromStorage || !store.GetCollection?.('favorite') || !store.GetCollection?.('hidden')) return fail('not-ready');
  if (identity() !== request.account) return fail('account-changed');
  const privacyReady = apps.m_privateAppsObserver?.getCurrentResult?.();
  if (privacyReady?.isSuccess !== true) return fail('privacy-unavailable');
  const validID = id => Number.isInteger(id) && id > 0 && id < 0x80000000;
  const member = (collection, id) => collection.apps?.has(id) === true;
  const readNative = async () => {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 2000);
    try {
      const response = await fetch('/cloudstorage/cloud-storage-namespace-1.json', {cache:'no-store',signal:controller.signal});
      if (!response.ok) throw new Error('cache');
      const value = await response.json();
      if (!Array.isArray(value)) throw new Error('cache');
      return new Map(value);
    } finally { clearTimeout(timer); }
  };
  const persisted = (entries, id, change) => {
    const entry = entries.get('user-collections.' + id);
    if (!entry || entry.is_deleted || typeof entry.value !== 'string') return false;
    const data = JSON.parse(entry.value);
    if (change.kind === 'create') return data.id === id;
    if (change.kind === 'name') return data.name === change.name;
    const added = Array.isArray(data.added) && data.added.includes(change.app);
    const removed = Array.isArray(data.removed) && data.removed.includes(change.app);
    return change.value ? added && !removed : !added;
  };
  const togglePrivate = async (appId, makePrivate) => {
    const hConn = apps.m_cm?.m_hSharedConnection;
    const sc = window.SteamClient?.SharedConnection;
    if (!hConn || (!sc?.SendMsgAndAwaitBinaryResponse && !sc?.SendMsgAndAwaitResponse)) return 'unsupported';
    const varint = v => { const out = []; let n = v >>> 0; while (n > 0x7f) { out.push((n & 0x7f) | 0x80); n >>>= 7; } out.push(n); return out; };
    const target = 'AccountPrivateApps.ToggleAppPrivacy#1';
    const hdr = [0x62, target.length, ...[...target].map(c => c.charCodeAt(0))];
    const body = [0x08, ...varint(appId), 0x10, makePrivate ? 1 : 0];
    const pkt = new Uint8Array(8 + hdr.length + body.length);
    const dv = new DataView(pkt.buffer);
    dv.setUint32(0, (151 | 0x80000000) >>> 0, true);
    dv.setUint32(4, hdr.length, true);
    pkt.set(hdr, 8);
    pkt.set(body, 8 + hdr.length);
    let bin = '';
    for (let i = 0; i < pkt.length; ++i) bin += String.fromCharCode(pkt[i]);
    const b64 = btoa(bin);
    let raw;
    try {
      if (sc.SendMsgAndAwaitBinaryResponse) raw = new Uint8Array(await sc.SendMsgAndAwaitBinaryResponse(hConn, b64));
      else {
        const s = atob(await sc.SendMsgAndAwaitResponse(hConn, b64));
        raw = new Uint8Array(s.length);
        for (let i = 0; i < s.length; ++i) raw[i] = s.charCodeAt(i);
      }
    } catch { return 'save-failed'; }
    if (!raw || raw.length < 8) return 'save-failed';
    const rdv = new DataView(raw.buffer, raw.byteOffset, raw.byteLength);
    const rhdrLen = rdv.getUint32(4, true);
    if (8 + rhdrLen > raw.length) return 'save-failed';
    let eresult = 2;
    for (let p = 8, end = 8 + rhdrLen; p < end;) {
      let tag = 0, shift = 0;
      while (p < end) { const b = raw[p++]; tag |= (b & 0x7f) << shift; if (!(b & 0x80)) break; shift += 7; }
      const field = tag >>> 3, wire = tag & 7;
      if (wire === 0) {
        let val = 0, sh = 0;
        while (p < end) { const b = raw[p++]; val |= (b & 0x7f) << sh; if (!(b & 0x80)) break; sh += 7; }
        if (field === 13) { eresult = val; break; }
      } else if (wire === 1) p += 8;
      else if (wire === 2) {
        let len = 0, sh = 0;
        while (p < end) { const b = raw[p++]; len |= (b & 0x7f) << sh; if (!(b & 0x80)) break; sh += 7; }
        p += len;
      } else if (wire === 5) p += 4;
      else break;
    }
    if (eresult !== 1) return 'save-failed';
    try { await apps.m_privateAppsObserver?.refetch?.(); } catch {}
    const deadline = Date.now() + 3000;
    while (Date.now() < deadline) {
      if (identity() !== request.account) return 'account-changed';
      if (apps.m_setPrivateApps?.has(appId) === makePrivate) return '';
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    return apps.m_setPrivateApps?.has(appId) === makePrivate ? '' : 'save-unconfirmed';
  };
  const ack = [], unavailable = [];
  let error = '';
  // Bounded serial writes: every operation uses the current collection object, never a whole stale snapshot.
  for (const [index, change] of request.changes.entries()) {
    if (identity() !== request.account) return fail('account-changed');
    if (!['member','name','hidden','create','private'].includes(change.kind)) { error = 'unsupported'; continue; }
    if (change.kind === 'private') {
      if (!validID(change.app) || typeof change.value !== 'boolean') { error = 'unsupported'; continue; }
      const overview = apps.GetAppOverviewByAppID(change.app);
      if (!overview || overview.BIsModOrShortcut()) { unavailable.push(index); continue; }
      if (apps.m_setPrivateApps?.has(change.app) === change.value) { ack.push(index); continue; }
      const err = await togglePrivate(change.app, change.value);
      if (err === 'account-changed') return fail('account-changed');
      if (err) { error = err; break; }
      ack.push(index);
      continue;
    }
    const id = change.kind === 'hidden' ? 'hidden' : change.collection.replace(/^user-collections\./, '');
    let collection = store.GetCollection(id);
    if (change.kind === 'create') {
      if (!/^uc-launchme-[a-f0-9]{16,64}$/.test(id) || typeof change.name !== 'string' || !change.name.trim() || change.name.length > 200) {
        error = 'unsupported'; continue;
      }
      if (!collection) {
        if ([...store.collectionsFromStorage.values()].some(c => c.displayName === change.name)) { error = 'name-conflict'; continue; }
        if (typeof store.NewUnsavedCollection !== 'function') { error = 'unsupported'; continue; }
        collection = store.NewUnsavedCollection(change.name, undefined, []);
        // Steam's id getter reads m_strId. Set our durable id before the first Save so a retry
        // after a lost reply reuses the same collection instead of creating a duplicate.
        if (!collection || typeof collection.m_strId !== 'string' || collection.m_strId !== collection.id ||
            store.collectionsFromStorage.has(collection.id)) { error = 'unsupported'; continue; }
        collection.m_strId = id;
        if (collection.id !== id) { error = 'unsupported'; continue; }
      }
      try { await collection.Save(); } catch { error = 'save-failed'; break; }
      if (identity() !== request.account) return fail('account-changed');
      collection = store.GetCollection(id);
    }
    if (!collection || !store.collectionsFromStorage.has(id)) { error = 'collection-missing'; continue; }
    if (change.kind === 'name') {
      if (store.BIsSystemCollectionId(id) || store.BIsPartnerCollectionId(id) || !change.name || change.name.length > 200) {
        error = 'unsupported'; continue;
      }
      if ([...store.collectionsFromStorage.values()].some(c => c.id !== id && c.displayName === change.name)) {
        error = 'name-conflict'; continue;
      }
      collection.displayName = change.name;
      try { await collection.Save(); } catch { error = 'save-failed'; break; }
    } else if (change.kind !== 'create') {
      if (!validID(change.app) || typeof change.value !== 'boolean') { error = 'unsupported'; continue; }
      const overview = apps.GetAppOverviewByAppID(change.app);
      // No record of the app (a removed demo, an ended playtest): Steam cannot apply it, ever.
      // Reported apart, not as an error, so it never holds the rest of the queue.
      if (!overview || overview.BIsModOrShortcut()) { unavailable.push(index); continue; }
      if (member(collection, change.app) === change.value) {
        // A previous fire-and-forget save may have failed after updating the UI. Retry that
        // persisted intent with an awaitable save, rather than getting stuck on the optimistic value.
        try {
          const native = await readNative();
          if (identity() !== request.account) return fail('account-changed');
          collection = store.GetCollection(id);
          if (collection && member(collection, change.app) === change.value && !persisted(native, id, change)) await collection.Save();
        } catch { error = 'save-failed'; break; }
      } else {
        if (id === 'hidden') store.SetAppsAsHidden([change.app], change.value);
        else if (id === 'favorite') store.SetAppsAsFavorite([change.app], change.value);
        else {
          const edit = collection.AsDragDropCollection();
          if (!edit) { error = 'unsupported'; break; }
          if (change.value) edit.AddApps([overview]); else edit.RemoveApps([overview]);
        }
      }
    }
    // SetAppsAsHidden/AddApps do not return their save promise. Verify Steam's persisted record,
    // not just the optimistic JS membership. Steam itself owns eventual cloud upload/retries.
    let verified = false;
    const deadline = Date.now() + 4500;
    while (Date.now() < deadline) {
      if (identity() !== request.account) return fail('account-changed');
      try {
        const native = await readNative();
        if (identity() !== request.account) return fail('account-changed');
        collection = store.GetCollection(id);
        const current = collection && (change.kind === 'create' ? collection.id === id : change.kind === 'name' ? collection.displayName === change.name : member(collection, change.app) === change.value);
        if (current && persisted(native, id, change)) { verified = true; break; }
      } catch {}
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    if (!verified) { error = 'save-unconfirmed'; break; }
    ack.push(index);
  }
  if (identity() !== request.account) return fail('account-changed');
  const collections = [];
  for (const c of store.collectionsFromStorage.values()) {
    if (c.id === 'hidden' || (store.BIsSystemCollectionId(c.id) && c.id !== 'favorite') || store.BIsPartnerCollectionId(c.id)) continue;
    collections.push({id:'user-collections.' + c.id, name:c.displayName, members:[...c.apps].filter(id => Number.isInteger(id) && id > 0 && id <= 0xffffffff)});
  }
  const hidden = [...store.GetCollection('hidden').apps].filter(validID);
  // Privacy is independent of "hidden"; never mutate it. A loaded observer is required for a complete snapshot.
  const privacy = apps.m_privateAppsObserver?.getCurrentResult?.();
  if (privacy?.isSuccess !== true) return {ok:false,error:'privacy-unavailable'};
  const privateApps = [...apps.m_setPrivateApps].filter(validID);
  const cloud = window.cloudStorageInternalState;
  return {ok:true,account:identity(),collections,hidden,privateApps,ack,unavailable,error,
    cloudPending:!!cloud?.m_mapDirtyKeys?.get(1)?.size};
}
)STEAM_BRIDGE";
