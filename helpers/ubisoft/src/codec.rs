// Adapted from Efxlve Launcher, GPL-3.0, revision 74ad874a. See ../NOTICE.md.
//! Protobuf messages for Ubisoft's Demux wire and its ownership/download
//! services.
//!
//! Field numbers come from the schemas published by YoobieRE and used by
//! Optima (GPL-3.0-or-later). Only the subset the launcher needs is encoded
//! here, so a service change shows up as an empty field rather than a compile
//! error in generated code.

use crate::proto::{
    for_each_field, push_bool, push_bytes, push_packed_u32, push_string, push_varint_field,
};

pub(crate) const CLIENT_ID: &str = "uplay_pc";

/// `mg.protocol.demux.Token` with the `ubi_v1` ticket in field 3.
fn token(ticket: &str) -> Vec<u8> {
    let mut out = Vec::new();
    push_string(&mut out, 3, ticket);
    out
}

/// A `Req` wrapped in `Upstream`.
fn request(request_id: u32, field: u32, body: &[u8]) -> Vec<u8> {
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, field, body);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

/// The ownership service's `Req` also carries the profile's ticket and session
/// id. The connection authentication alone is not enough for every service.
fn push_ownership_auth(req: &mut Vec<u8>, ticket: &str, session_id: &str) {
    if !ticket.is_empty() {
        push_string(req, 30, ticket);
    }
    if !session_id.is_empty() {
        push_string(req, 31, session_id);
    }
}

/// A `Push` wrapped in `Upstream`.
fn push(field: u32, body: &[u8]) -> Vec<u8> {
    let mut p = Vec::new();
    push_bytes(&mut p, field, body);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 2, &p);
    upstream
}

/// Answer the server's `KeepAlivePush`; UplayKit sends the same empty push back
/// and a client that stays silent can have its service connections dropped.
pub(crate) fn keep_alive_push() -> Vec<u8> {
    push(3, &[])
}

pub(crate) fn authenticate_request(request_id: u32, ticket: &str) -> Vec<u8> {
    let token = token(ticket);
    let mut auth = Vec::new();
    push_bytes(&mut auth, 1, &token);
    push_string(&mut auth, 2, CLIENT_ID);
    push_bool(&mut auth, 4, false);
    request(request_id, 2, &auth)
}

pub(crate) fn open_connection_request(request_id: u32, service: &str) -> Vec<u8> {
    let mut open = Vec::new();
    push_string(&mut open, 2, service);
    request(request_id, 3, &open)
}

pub(crate) fn patch_info_request(request_id: u32) -> Vec<u8> {
    let mut patch = Vec::new();
    push_string(&mut patch, 1, "DEFAULT");
    push_bool(&mut patch, 2, false);
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 5, &patch);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

pub(crate) fn client_version_push(version: u32) -> Vec<u8> {
    let mut body = Vec::new();
    push_varint_field(&mut body, 1, u64::from(version));
    push(4, &body)
}

pub(crate) fn data_push(connection_id: u32, data: &[u8]) -> Vec<u8> {
    let mut message = Vec::new();
    push_varint_field(&mut message, 1, u64::from(connection_id));
    push_bytes(&mut message, 2, data);
    push(1, &message)
}

#[derive(Debug, Clone, Copy, Default)]
pub(crate) struct AuthRsp {
    pub success: bool,
    pub expired: bool,
    pub banned: bool,
}

#[derive(Debug, Clone, Copy, Default)]
pub(crate) struct OpenRsp {
    pub connection_id: u32,
    pub success: bool,
}

#[derive(Debug, Clone, Default)]
pub(crate) struct Rsp {
    pub request_id: u32,
    pub auth: Option<AuthRsp>,
    pub open: Option<OpenRsp>,
    pub patch_version: Option<u32>,
}

#[derive(Debug, Clone, Default)]
pub(crate) struct DataMessage {
    pub connection_id: u32,
    pub data: Vec<u8>,
}

#[derive(Debug, Clone, Default)]
pub(crate) struct Push {
    pub data: Option<DataMessage>,
    pub client_outdated: bool,
    pub closed_connection: Option<u32>,
    pub close_code: u32,
    pub keep_alive: bool,
}

#[derive(Debug, Clone, Default)]
pub(crate) struct Downstream {
    pub response: Option<Rsp>,
    pub push: Option<Push>,
}

fn parse_auth_rsp(payload: &[u8]) -> AuthRsp {
    let mut out = AuthRsp::default();
    for_each_field(
        payload,
        |_, _| {},
        |field, value| match field {
            1 => out.success = value != 0,
            2 => out.expired = value != 0,
            3 => out.banned = value != 0,
            _ => {}
        },
    );
    out
}

fn parse_open_rsp(payload: &[u8]) -> OpenRsp {
    let mut out = OpenRsp::default();
    for_each_field(
        payload,
        |_, _| {},
        |field, value| match field {
            1 => out.connection_id = value as u32,
            2 => out.success = value != 0,
            _ => {}
        },
    );
    out
}

fn parse_rsp(payload: &[u8]) -> Rsp {
    let mut out = Rsp::default();
    for_each_field(
        payload,
        |field, bytes| match field {
            2 => out.auth = Some(parse_auth_rsp(bytes)),
            3 => out.open = Some(parse_open_rsp(bytes)),
            5 => {
                for_each_field(
                    bytes,
                    |_, _| {},
                    |inner, value| {
                        if inner == 5 {
                            out.patch_version = Some(value as u32);
                        }
                    },
                );
            }
            _ => {}
        },
        |field, value| {
            if field == 1 {
                out.request_id = value as u32;
            }
        },
    );
    out
}

fn parse_data(payload: &[u8]) -> DataMessage {
    let mut out = DataMessage::default();
    for_each_field(
        payload,
        |field, bytes| {
            if field == 2 {
                out.data = bytes.to_vec();
            }
        },
        |field, value| {
            if field == 1 {
                out.connection_id = value as u32;
            }
        },
    );
    out
}

fn parse_push_message(payload: &[u8]) -> Push {
    let mut out = Push::default();
    for_each_field(
        payload,
        |field, bytes| match field {
            1 => out.data = Some(parse_data(bytes)),
            2 => {
                let mut closed = 0u32;
                let mut code = 0u32;
                for_each_field(
                    bytes,
                    |_, _| {},
                    |inner, value| match inner {
                        1 => closed = value as u32,
                        2 => code = value as u32,
                        _ => {}
                    },
                );
                out.closed_connection = Some(closed);
                out.close_code = code;
            }
            3 => out.keep_alive = true,
            5 => out.client_outdated = true,
            _ => {}
        },
        |_, _| {},
    );
    out
}

pub(crate) fn parse_downstream(payload: &[u8]) -> Downstream {
    let mut out = Downstream::default();
    for_each_field(
        payload,
        |field, bytes| match field {
            1 => out.response = Some(parse_rsp(bytes)),
            2 => out.push = Some(parse_push_message(bytes)),
            _ => {}
        },
        |_, _| {},
    );
    out
}

/// One owned product from `ownership_service.InitializeRsp`.
#[derive(Debug, Clone, Default)]
pub(crate) struct OwnedGame {
    pub product_id: u32,
    pub uplay_id: u32,
    pub product_type: u32,
    pub owned: bool,
    pub configuration: String,
    pub latest_manifest: String,
}

fn parse_owned_game(payload: &[u8]) -> OwnedGame {
    let mut out = OwnedGame::default();
    for_each_field(
        payload,
        |field, bytes| match field {
            17 => out.configuration = String::from_utf8_lossy(bytes).to_string(),
            21 => out.latest_manifest = String::from_utf8_lossy(bytes).to_string(),
            _ => {}
        },
        |field, value| match field {
            1 => out.product_id = value as u32,
            8 => out.product_type = value as u32,
            19 => out.uplay_id = value as u32,
            20 => out.owned = value != 0,
            _ => {}
        },
    );
    out
}

fn parse_owned_games(payload: &[u8]) -> Vec<OwnedGame> {
    let mut out = Vec::new();
    for_each_field(
        payload,
        |field, bytes| {
            if field == 1 {
                out.push(parse_owned_game(bytes));
            }
        },
        |_, _| {},
    );
    out
}

pub(crate) fn ownership_initialize_request(
    request_id: u32,
    ticket: &str,
    session_id: &str,
) -> Vec<u8> {
    let mut init = Vec::new();
    push_bool(&mut init, 2, true);
    // The service rejects an initialize that does not name a protocol version.
    push_varint_field(&mut init, 3, 7);
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 2, &init);
    push_ownership_auth(&mut req, ticket, session_id);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

/// Unwrap `ownership.Downstream` -> `Rsp` -> the message in `field`.
fn service_body(payload: &[u8], field: u32) -> Vec<u8> {
    let mut rsp = Vec::new();
    for_each_field(
        payload,
        |outer, bytes| {
            if outer == 1 {
                rsp = bytes.to_vec();
            }
        },
        |_, _| {},
    );
    let mut body = Vec::new();
    for_each_field(
        &rsp,
        |inner, bytes| {
            if inner == field {
                body = bytes.to_vec();
            }
        },
        |_, _| {},
    );
    body
}

pub(crate) fn parse_initialize_rsp(payload: &[u8]) -> (bool, Vec<OwnedGame>) {
    let body = service_body(payload, 2);
    let mut success = false;
    let mut games = Vec::new();
    for_each_field(
        &body,
        |field, bytes| {
            if field == 2 {
                games = parse_owned_games(bytes);
            }
        },
        |field, value| {
            if field == 1 {
                success = value != 0;
            }
        },
    );
    (success, games)
}

/// `ach_frontend.ReadAchievementsReq`: the account and the product whose
/// achievements to read. This service takes the raw `Req`, without the
/// ownership service's `Upstream` wrapper.
pub(crate) fn achievements_request(
    request_id: u32,
    user_id: &str,
    product_id: &str,
    platform_id: &str,
) -> Vec<u8> {
    let mut product = Vec::new();
    push_string(&mut product, 1, product_id);
    push_string(&mut product, 2, platform_id);
    let mut read = Vec::new();
    push_string(&mut read, 1, user_id);
    push_bytes(&mut read, 2, &product);
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 3, &read);
    req
}

fn parse_achievement_records(payload: &[u8], out: &mut Vec<(u32, u64)>) {
    // Achievements -> repeated Achievement { id=1, timestamp=2 }.
    for_each_field(
        payload,
        |field, bytes| {
            if field != 1 {
                return;
            }
            let mut id = 0u32;
            let mut timestamp = 0u64;
            for_each_field(
                bytes,
                |_, _| {},
                |inner, value| match inner {
                    1 => id = value as u32,
                    2 => timestamp = value,
                    _ => {}
                },
            );
            if id != 0 {
                let seconds = if timestamp > 10_000_000_000 {
                    timestamp / 1000
                } else {
                    timestamp
                };
                out.push((id, seconds));
            }
        },
        |_, _| {},
    );
}

fn parse_achievement_blob(payload: &[u8], out: &mut Vec<(u32, u64)>) {
    // AchievementBlob -> repeated ProductAchievements; the latter holds
    // Achievements in field 2.
    for_each_field(
        payload,
        |field, product| {
            if field != 1 {
                return;
            }
            for_each_field(
                product,
                |inner, achievements| {
                    if inner == 2 {
                        parse_achievement_records(achievements, out);
                    }
                },
                |_, _| {},
            );
        },
        |_, _| {},
    );
}

/// `ach_frontend` answers with a raw `Rsp`; the Demux wrapper is tolerated too.
pub(crate) fn parse_achievements_rsp(payload: &[u8]) -> Vec<(u32, u64)> {
    let mut out = Vec::new();
    let mut found = false;
    for_each_field(
        payload,
        |field, read_rsp| {
            if field != 3 {
                return;
            }
            found = true;
            for_each_field(
                read_rsp,
                |inner, blob| {
                    if inner == 2 {
                        parse_achievement_blob(blob, &mut out);
                    }
                },
                |_, _| {},
            );
        },
        |_, _| {},
    );
    if !found {
        for_each_field(
            payload,
            |outer, rsp| {
                if outer != 1 {
                    return;
                }
                for_each_field(
                    rsp,
                    |field, read_rsp| {
                        if field != 3 {
                            return;
                        }
                        for_each_field(
                            read_rsp,
                            |inner, blob| {
                                if inner == 2 {
                                    parse_achievement_blob(blob, &mut out);
                                }
                            },
                            |_, _| {},
                        );
                    },
                    |_, _| {},
                );
            },
            |_, _| {},
        );
    }
    out
}

pub(crate) fn ownership_manifests_request(
    request_id: u32,
    product_ids: &[u32],
    ticket: &str,
    session_id: &str,
) -> Vec<u8> {
    let mut asked = Vec::new();
    push_packed_u32(&mut asked, 1, product_ids);
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 10, &asked);
    push_ownership_auth(&mut req, ticket, session_id);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

pub(crate) fn parse_manifests_rsp(payload: &[u8]) -> Vec<(u32, String)> {
    let body = service_body(payload, 10);
    let mut out = Vec::new();
    for_each_field(
        &body,
        |field, bytes| {
            if field != 2 {
                return;
            }
            let mut product_id = 0u32;
            let mut manifest = String::new();
            for_each_field(
                bytes,
                |inner, value| {
                    if inner == 3 {
                        manifest = String::from_utf8_lossy(value).to_string();
                    }
                },
                |inner, value| {
                    if inner == 2 {
                        product_id = value as u32;
                    }
                },
            );
            if product_id != 0 && !manifest.is_empty() {
                out.push((product_id, manifest));
            }
        },
        |_, _| {},
    );
    out
}

/// `GetProductConfigReq`: one product's configuration, whether or not the
/// ownership row is in this account's list. A catalog-only entry needs this to
/// reach its achievement hash.
pub(crate) fn product_config_request(
    request_id: u32,
    product_id: u32,
    ticket: &str,
    session_id: &str,
) -> Vec<u8> {
    let mut body = Vec::new();
    push_varint_field(&mut body, 1, u64::from(product_id));
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 9, &body);
    push_ownership_auth(&mut req, ticket, session_id);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

pub(crate) fn parse_product_config(payload: &[u8]) -> Option<String> {
    let body = service_body(payload, 9);
    let mut success = false;
    let mut configuration = String::new();
    for_each_field(
        &body,
        |field, bytes| {
            if field == 3 {
                configuration = String::from_utf8_lossy(bytes).to_string();
            }
        },
        |field, value| {
            if field == 1 {
                success = value == 1;
            }
        },
    );
    (success && !configuration.trim().is_empty()).then_some(configuration)
}

pub(crate) fn ownership_token_request(
    request_id: u32,
    product_id: u32,
    ticket: &str,
    session_id: &str,
) -> Vec<u8> {
    let mut body = Vec::new();
    push_varint_field(&mut body, 1, u64::from(product_id));
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 28, &body);
    push_ownership_auth(&mut req, ticket, session_id);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

pub(crate) fn parse_ownership_token(payload: &[u8]) -> Option<String> {
    let body = service_body(payload, 27);
    let mut success = false;
    let mut token = String::new();
    for_each_field(
        &body,
        |field, bytes| {
            if field == 2 {
                token = String::from_utf8_lossy(bytes).to_string();
            }
        },
        |field, value| {
            if field == 1 {
                success = value != 0;
            }
        },
    );
    (success && !token.is_empty()).then_some(token)
}

pub(crate) fn download_initialize_request(request_id: u32, ownership_token: &str) -> Vec<u8> {
    let mut init = Vec::new();
    push_string(&mut init, 5, ownership_token);
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 2, &init);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

pub(crate) fn download_urls_request(request_id: u32, product_id: u32, paths: &[String]) -> Vec<u8> {
    let mut one = Vec::new();
    push_varint_field(&mut one, 1, u64::from(product_id));
    for path in paths {
        push_string(&mut one, 2, path);
    }
    let mut url_req = Vec::new();
    push_bytes(&mut url_req, 1, &one);
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 3, &url_req);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

/// Pull the signed URLs out of `download_service.Downstream`.
pub(crate) fn parse_download_urls(payload: &[u8]) -> Vec<String> {
    let mut urls = Vec::new();
    for_each_field(
        payload,
        |field, rsp| {
            if field != 1 {
                return;
            }
            for_each_field(
                rsp,
                |inner, url_rsp| {
                    if inner != 3 {
                        return;
                    }
                    for_each_field(
                        url_rsp,
                        |url_field, url_response| {
                            if url_field != 1 {
                                return;
                            }
                            for_each_field(
                                url_response,
                                |download_field, download_urls| {
                                    if download_field != 2 {
                                        return;
                                    }
                                    for_each_field(
                                        download_urls,
                                        |url_field, url| {
                                            if url_field == 1 {
                                                urls.push(String::from_utf8_lossy(url).to_string());
                                            }
                                        },
                                        |_, _| {},
                                    );
                                },
                                |_, _| {},
                            );
                        },
                        |_, _| {},
                    );
                },
                |_, _| {},
            );
        },
        |_, _| {},
    );
    urls
}

/// One signed object the `cloudsave_service` prepared for a slot.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub(crate) struct CloudsaveUrl {
    pub header: String,
    pub url: String,
}

/// Get an existing cloud save object; the service also has Put (1) and
/// Delete (3), but the launcher never writes or removes cloud progress.
pub(crate) const CLOUDSAVE_GET: u32 = 2;

pub(crate) fn cloudsave_url_request(
    request_id: u32,
    ownership_token: &str,
    uplay_id: u32,
    method: u32,
    items: &[String],
) -> Vec<u8> {
    let mut body = Vec::new();
    push_string(&mut body, 1, ownership_token);
    push_varint_field(&mut body, 2, u64::from(uplay_id));
    push_varint_field(&mut body, 3, u64::from(method));
    for item in items {
        let mut entry = Vec::new();
        push_string(&mut entry, 1, item);
        push_bytes(&mut body, 4, &entry);
    }
    let mut req = Vec::new();
    push_varint_field(&mut req, 1, u64::from(request_id));
    push_bytes(&mut req, 2, &body);
    let mut upstream = Vec::new();
    push_bytes(&mut upstream, 1, &req);
    upstream
}

/// `Rsp.cloudsave_url_rsp` carries the status and one signed request per item.
pub(crate) fn parse_cloudsave_urls(payload: &[u8]) -> (u32, Vec<CloudsaveUrl>) {
    let body = service_body(payload, 2);
    let mut status = 0u32;
    let mut urls = Vec::new();
    for_each_field(
        &body,
        |field, entry| {
            if field != 2 {
                return;
            }
            let mut header = String::new();
            let mut url = String::new();
            for_each_field(
                entry,
                |inner, value| match inner {
                    1 => header = String::from_utf8_lossy(value).to_string(),
                    2 => url = String::from_utf8_lossy(value).to_string(),
                    _ => {}
                },
                |_, _| {},
            );
            if !url.is_empty() {
                urls.push(CloudsaveUrl { header, url });
            }
        },
        |field, value| {
            if field == 1 {
                status = value as u32;
            }
        },
    );
    (status, urls)
}

/// Decode a packed or unpacked repeated uint32 field.

#[cfg(test)]
mod tests {
    use super::*;
    use crate::proto::packed_u32;

    #[test]
    fn authenticate_request_carries_the_ticket_and_client_id() {
        let bytes = authenticate_request(7, "ticket-value");
        let mut request_id = 0u32;
        let mut ticket = String::new();
        let mut client = String::new();
        for_each_field(
            &bytes,
            |field, upstream| {
                if field != 1 {
                    return;
                }
                for_each_field(
                    upstream,
                    |inner, request| {
                        if inner != 2 {
                            return;
                        }
                        for_each_field(
                            request,
                            |auth_field, auth| {
                                if auth_field == 1 {
                                    for_each_field(
                                        auth,
                                        |token_field, token| {
                                            if token_field == 3 {
                                                ticket = String::from_utf8_lossy(token).to_string();
                                            }
                                        },
                                        |_, _| {},
                                    );
                                } else if auth_field == 2 {
                                    client = String::from_utf8_lossy(auth).to_string();
                                }
                            },
                            |_, _| {},
                        );
                    },
                    |inner, value| {
                        if inner == 1 {
                            request_id = value as u32;
                        }
                    },
                );
            },
            |_, _| {},
        );
        assert_eq!(request_id, 7);
        assert_eq!(ticket, "ticket-value");
        assert_eq!(client, CLIENT_ID);
    }

    #[test]
    fn packed_product_ids_round_trip() {
        let ids = [12u32, 34, 56];
        let bytes = ownership_manifests_request(2, &ids, "", "");
        // The request nests Req field 10 -> packed field 1.
        let mut found = false;
        for_each_field(
            &bytes,
            |field, upstream| {
                if field != 1 {
                    return;
                }
                for_each_field(
                    upstream,
                    |inner, req| {
                        if inner != 10 {
                            return;
                        }
                        for_each_field(
                            req,
                            |packed_field, payload| {
                                if packed_field == 1 {
                                    assert_eq!(packed_u32(payload), ids);
                                    found = true;
                                }
                            },
                            |_, _| {},
                        );
                    },
                    |_, _| {},
                );
            },
            |_, _| {},
        );
        assert!(found);
    }

    #[test]
    fn keepalive_push_is_parsed_and_answered() {
        // Server -> client: Downstream.push.keep_alive (field 2 -> 3).
        let mut push = Vec::new();
        push_bytes(&mut push, 3, &[]);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 2, &push);
        let parsed = parse_downstream(&downstream);
        assert!(parsed.push.expect("push").keep_alive);

        // Client -> server: Upstream.push.keep_alive (field 2 -> 3).
        let reply = keep_alive_push();
        let mut found = false;
        for_each_field(
            &reply,
            |outer, push| {
                if outer != 2 {
                    return;
                }
                for_each_field(
                    push,
                    |field, _| {
                        if field == 3 {
                            found = true;
                        }
                    },
                    |_, _| {},
                );
            },
            |_, _| {},
        );
        assert!(found);
    }

    #[test]
    fn ownership_requests_carry_the_session_ticket() {
        let bytes = ownership_initialize_request(1, "ticket", "session");
        let mut ticket = String::new();
        let mut session = String::new();
        for_each_field(
            &bytes,
            |outer, req| {
                if outer != 1 {
                    return;
                }
                for_each_field(
                    req,
                    |field, value| match field {
                        30 => ticket = String::from_utf8_lossy(value).to_string(),
                        31 => session = String::from_utf8_lossy(value).to_string(),
                        _ => {}
                    },
                    |_, _| {},
                );
            },
            |_, _| {},
        );
        assert_eq!(ticket, "ticket");
        assert_eq!(session, "session");
    }

    #[test]
    fn owned_game_fields_are_read_from_the_service_schema() {
        let mut config = Vec::new();
        push_string(&mut config, 3, "root:\n  name: GAMENAME\n");
        let mut game = Vec::new();
        push_varint_field(&mut game, 1, 123);
        push_varint_field(&mut game, 8, 0);
        push_varint_field(&mut game, 19, 456);
        push_varint_field(&mut game, 20, 1);
        push_bytes(&mut game, 17, &config);
        push_string(&mut game, 21, "manifest-123");
        let mut owned = Vec::new();
        push_bytes(&mut owned, 1, &game);
        let mut init = Vec::new();
        push_bool(&mut init, 1, true);
        push_bytes(&mut init, 2, &owned);
        let mut rsp = Vec::new();
        push_bytes(&mut rsp, 2, &init);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 1, &rsp);
        let (success, games) = parse_initialize_rsp(&downstream);
        assert!(success);
        assert_eq!(games.len(), 1);
        assert_eq!(games[0].product_id, 123);
        assert_eq!(games[0].uplay_id, 456);
        assert!(games[0].owned);
        assert_eq!(games[0].latest_manifest, "manifest-123");
        assert!(games[0].configuration.contains("GAMENAME"));
    }

    #[test]
    fn achievements_request_names_the_account_and_product() {
        let bytes = achievements_request(7, "user-id", "635", "PC");
        let mut user = String::new();
        let mut product = String::new();
        let mut platform = String::new();
        for_each_field(
            &bytes,
            |field, value| match field {
                3 => {
                    for_each_field(
                        value,
                        |inner, value| match inner {
                            1 => user = String::from_utf8_lossy(value).to_string(),
                            2 => {
                                for_each_field(
                                    value,
                                    |product_field, value| match product_field {
                                        1 => product = String::from_utf8_lossy(value).to_string(),
                                        2 => platform = String::from_utf8_lossy(value).to_string(),
                                        _ => {}
                                    },
                                    |_, _| {},
                                );
                            }
                            _ => {}
                        },
                        |_, _| {},
                    );
                }
                _ => {}
            },
            |_, _| {},
        );
        assert_eq!(user, "user-id");
        assert_eq!(product, "635");
        assert_eq!(platform, "PC");
    }

    #[test]
    fn product_configuration_reads_the_yaml_and_names_the_product() {
        let request = product_config_request(4, 5405, "", "");
        let mut requested_product = 0u32;
        for_each_field(
            &request,
            |field, upstream| {
                if field != 1 {
                    return;
                }
                for_each_field(
                    upstream,
                    |inner, body| {
                        if inner != 9 {
                            return;
                        }
                        for_each_field(
                            body,
                            |_, _| {},
                            |body_field, value| {
                                if body_field == 1 {
                                    requested_product = value as u32;
                                }
                            },
                        );
                    },
                    |_, _| {},
                );
            },
            |_, _| {},
        );
        assert_eq!(requested_product, 5405);

        // GetProductConfigRsp is Rsp field 9; result 1, configuration 3.
        let mut config = Vec::new();
        push_varint_field(&mut config, 1, 1);
        push_string(
            &mut config,
            3,
            "root:\n  name: FENYX\n  achievements: abc\n",
        );
        let mut rsp = Vec::new();
        push_varint_field(&mut rsp, 1, 4);
        push_bytes(&mut rsp, 9, &config);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 1, &rsp);
        let configuration = parse_product_config(&downstream).expect("configuration");
        assert!(configuration.contains("FENYX"));
        assert!(configuration.contains("achievements: abc"));
    }

    #[test]
    fn manifest_token_and_ticket_responses_are_unwrapped() {
        // DeprecatedGetLatestManifestsRsp is Rsp field 10.
        let mut manifest = Vec::new();
        push_varint_field(&mut manifest, 1, 1);
        push_varint_field(&mut manifest, 2, 7);
        push_string(&mut manifest, 3, "abc");
        let mut manifests = Vec::new();
        push_varint_field(&mut manifests, 1, 1);
        push_bytes(&mut manifests, 2, &manifest);
        let mut rsp = Vec::new();
        push_bytes(&mut rsp, 10, &manifests);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 1, &rsp);
        assert_eq!(
            parse_manifests_rsp(&downstream),
            vec![(7, "abc".to_string())]
        );

        // OwnershipTokenRsp is Rsp field 27.
        let mut token = Vec::new();
        push_bool(&mut token, 1, true);
        push_string(&mut token, 2, "ownership-token");
        let mut rsp = Vec::new();
        push_bytes(&mut rsp, 27, &token);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 1, &rsp);
        assert_eq!(
            parse_ownership_token(&downstream).as_deref(),
            Some("ownership-token")
        );
    }

    #[test]
    fn cloudsave_request_names_each_item_and_the_get_method() {
        let items = vec![
            "upcCloudSaveUplayId_635/1.savegame".to_string(),
            "upcCloudSaveUplayId_635/3.savegame".to_string(),
        ];
        let bytes = cloudsave_url_request(9, "ownership-token", 635, CLOUDSAVE_GET, &items);
        let mut request_id = 0u32;
        let mut token = String::new();
        let mut uplay_id = 0u32;
        let mut method = 0u32;
        let mut names = Vec::new();
        for_each_field(
            &bytes,
            |outer, upstream| {
                if outer != 1 {
                    return;
                }
                for_each_field(
                    upstream,
                    |inner, req| {
                        if inner != 2 {
                            return;
                        }
                        for_each_field(
                            req,
                            |body_field, body| match body_field {
                                1 => token = String::from_utf8_lossy(body).to_string(),
                                4 => for_each_field(
                                    body,
                                    |item_field, item| {
                                        if item_field == 1 {
                                            names.push(String::from_utf8_lossy(item).to_string());
                                        }
                                    },
                                    |_, _| {},
                                ),
                                _ => {}
                            },
                            |body_field, value| match body_field {
                                2 => uplay_id = value as u32,
                                3 => method = value as u32,
                                _ => {}
                            },
                        );
                    },
                    |inner, value| {
                        if inner == 1 {
                            request_id = value as u32;
                        }
                    },
                );
            },
            |_, _| {},
        );
        assert_eq!(request_id, 9);
        assert_eq!(token, "ownership-token");
        assert_eq!(uplay_id, 635);
        assert_eq!(method, CLOUDSAVE_GET);
        assert_eq!(names, items);
    }

    #[test]
    fn cloudsave_response_keeps_status_header_and_url() {
        let mut signed = Vec::new();
        push_string(&mut signed, 1, "x-amz-meta: 1");
        push_string(&mut signed, 2, "https://example.invalid/1.savegame");
        let mut cloudsave = Vec::new();
        push_varint_field(&mut cloudsave, 1, 1);
        push_bytes(&mut cloudsave, 2, &signed);
        // Downstream -> Rsp -> cloudsave_url_rsp.
        let mut rsp = Vec::new();
        push_varint_field(&mut rsp, 1, 4);
        push_bytes(&mut rsp, 2, &cloudsave);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 1, &rsp);
        let (status, urls) = parse_cloudsave_urls(&downstream);
        assert_eq!(status, 1);
        assert_eq!(urls.len(), 1);
        assert_eq!(urls[0].header, "x-amz-meta: 1");
        assert_eq!(urls[0].url, "https://example.invalid/1.savegame");
    }

    #[test]
    fn denied_cloudsave_response_has_no_urls() {
        let mut cloudsave = Vec::new();
        push_varint_field(&mut cloudsave, 1, 3);
        let mut rsp = Vec::new();
        push_varint_field(&mut rsp, 1, 4);
        push_bytes(&mut rsp, 2, &cloudsave);
        let mut downstream = Vec::new();
        push_bytes(&mut downstream, 1, &rsp);
        let (status, urls) = parse_cloudsave_urls(&downstream);
        assert_eq!(status, 3);
        assert!(urls.is_empty());
    }
}
