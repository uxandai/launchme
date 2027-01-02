// Adapted from Efxlve Launcher, GPL-3.0, revision 74ad874a. See ../NOTICE.md.
//! Ubisoft's signed install manifest.
//!
//! The CDN serves `manifests/<id>.manifest` with a 356-byte header in front of a
//! zlib stream. The inflated bytes are a `mg.protocol.download.Manifest`:
//! chunks contain files, and each file contains slices. Slices are compressed,
//! not encrypted, so the same manifest drives both the download plan and the
//! integrity checks.

use std::collections::HashMap;
use std::io::Read;

use serde::{Deserialize, Serialize};

use crate::proto::{for_each_field, push_bytes};

const MANIFEST_HEADER: usize = 356;
const LOCAL_CACHE: &str = "efxlve_install.json";

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub(crate) struct ManifestSlice {
    pub size: u32,
    pub download_size: Option<u32>,
    pub download_sha1: Vec<u8>,
    /// SHA-1 of the decompressed bytes, from `File.slices[i]`.
    pub content_sha1: Vec<u8>,
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub(crate) struct ManifestFile {
    pub name: String,
    pub size: u64,
    pub is_dir: bool,
    pub slices: Vec<ManifestSlice>,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub(crate) struct Manifest {
    pub compression_method: i32,
    pub chunks_version: Option<u32>,
    #[serde(default)]
    pub chunk_ids: Vec<u32>,
    pub files: Vec<ManifestFile>,
    #[serde(skip)]
    pub raw_bytes: Vec<u8>,
}

impl PartialEq for Manifest {
    fn eq(&self, other: &Self) -> bool {
        self.compression_method == other.compression_method
            && self.chunks_version == other.chunks_version
            && self.chunk_ids == other.chunk_ids
            && self.files == other.files
    }
}

impl Eq for Manifest {}

impl Manifest {
    pub(crate) fn total_bytes(&self) -> u64 {
        self.files.iter().map(|file| file.size).sum()
    }

    pub(crate) fn total_slices(&self) -> usize {
        self.files.iter().map(|file| file.slices.len()).sum()
    }
}

struct ParsedChunk {
    id: Option<u32>,
    language: String,
    files: Vec<ManifestFile>,
}

/// Decode the manifest body after the fixed CDN header has been stripped and the
/// zlib stream inflated.
pub(crate) fn parse_manifest(inflated: &[u8]) -> Manifest {
    let mut manifest = Manifest::default();
    let mut index_by_path: HashMap<String, (usize, u8)> = HashMap::new();
    for_each_field(
        inflated,
        |field, bytes| {
            if field == 4 {
                let chunk = parse_chunk(bytes);
                if let Some(id) = chunk.id {
                    if !manifest.chunk_ids.contains(&id) {
                        manifest.chunk_ids.push(id);
                    }
                }
                let priority = language_priority(&chunk.language);
                for file in chunk.files {
                    let key = file.name.replace('/', "\\").to_ascii_lowercase();
                    if let Some(&(existing_idx, existing_prio)) = index_by_path.get(&key) {
                        if priority > existing_prio {
                            manifest.files[existing_idx] = file;
                            index_by_path.insert(key, (existing_idx, priority));
                        }
                    } else {
                        let idx = manifest.files.len();
                        index_by_path.insert(key, (idx, priority));
                        manifest.files.push(file);
                    }
                }
            }
        },
        |field, value| match field {
            7 => manifest.chunks_version = Some(value as u32),
            21 => manifest.compression_method = value as i32,
            _ => {}
        },
    );
    manifest
}

fn language_priority(language: &str) -> u8 {
    let trimmed = language.trim().to_ascii_lowercase();
    if trimmed.is_empty() {
        3
    } else if trimmed == "en-us" || trimmed == "en" || trimmed.starts_with("en-") {
        2
    } else {
        1
    }
}

fn parse_chunk(payload: &[u8]) -> ParsedChunk {
    let mut id = None;
    let mut language = String::new();
    let mut files = Vec::new();
    for_each_field(
        payload,
        |field, bytes| match field {
            2 => language = String::from_utf8_lossy(bytes).trim().to_string(),
            3 => {
                if let Some(file) = parse_file(bytes) {
                    files.push(file);
                }
            }
            _ => {}
        },
        |field, value| {
            if field == 1 {
                id = Some(value as u32);
            }
        },
    );
    ParsedChunk {
        id,
        language,
        files,
    }
}

fn parse_file(payload: &[u8]) -> Option<ManifestFile> {
    let mut file = ManifestFile::default();
    let mut content_hashes: Vec<Vec<u8>> = Vec::new();
    let mut raw_slices: Vec<ManifestSlice> = Vec::new();
    for_each_field(
        payload,
        |field, bytes| match field {
            1 => file.name = String::from_utf8_lossy(bytes).to_string(),
            4 => content_hashes.push(bytes.to_vec()),
            7 => raw_slices.push(parse_slice(bytes)),
            _ => {}
        },
        |field, value| match field {
            2 => file.size = value,
            3 => file.is_dir = value != 0,
            _ => {}
        },
    );
    if file.name.is_empty() {
        return None;
    }
    for (index, mut slice) in raw_slices.into_iter().enumerate() {
        slice.content_sha1 = content_hashes.get(index).cloned().unwrap_or_default();
        file.slices.push(slice);
    }
    Some(file)
}

fn parse_slice(payload: &[u8]) -> ManifestSlice {
    let mut slice = ManifestSlice::default();
    for_each_field(
        payload,
        |field, bytes| {
            if field == 3 {
                slice.download_sha1 = bytes.to_vec();
            }
        },
        |field, value| match field {
            1 => slice.size = value as u32,
            2 => slice.download_size = Some(value as u32),
            _ => {}
        },
    );
    slice
}

#[derive(Serialize, Deserialize)]
struct LocalCache {
    manifest_id: String,
    manifest: Manifest,
}

/// Keep the manifest a launcher install already fetched. It lets a signed-out
/// user re-adopt the folder and verify its files without the ownership service,
/// and also writes `uplay_install.manifest` / `uplay_install.state` when the
/// raw CDN bytes are available so the install matches the Connect layout.
pub(crate) fn write_local_cache(
    install_dir: &std::path::Path,
    manifest: &Manifest,
    manifest_id: &str,
) -> Result<(), String> {
    if !manifest.raw_bytes.is_empty() {
        let _ = std::fs::write(
            install_dir.join("uplay_install.manifest"),
            &manifest.raw_bytes,
        );
    }
    if !manifest_id.trim().is_empty()
        && (!manifest.raw_bytes.is_empty() || !install_dir.join("uplay_install.state").exists())
    {
        let mut state = Vec::new();
        push_bytes(&mut state, 1, manifest_id.trim().as_bytes());
        let _ = std::fs::write(install_dir.join("uplay_install.state"), state);
    }
    let cache = LocalCache {
        manifest_id: manifest_id.to_string(),
        manifest: manifest.clone(),
    };
    let text = serde_json::to_string(&cache)
        .map_err(|error| format!("serializing the local manifest: {error}"))?;
    let path = install_dir.join(LOCAL_CACHE);
    std::fs::write(&path, text).map_err(|error| format!("writing {}: {error}", path.display()))?;
    Ok(())
}

/// Append a sidecar suffix (such as `".efxlve-old"` or `".efxlve-part"`) to
/// the full file name without replacing the existing extension, so sibling
/// files like `patch.dat` and `patch.fat` never collide.
pub(crate) fn sidecar_path(path: &std::path::Path, suffix: &str) -> std::path::PathBuf {
    let mut raw = path.as_os_str().to_os_string();
    raw.push(suffix);
    std::path::PathBuf::from(raw)
}

/// Read the manifest id recorded by Ubisoft Connect in `uplay_install.state`.
pub(crate) fn read_connect_state_manifest_id(install_dir: &std::path::Path) -> Option<String> {
    let state = std::fs::read(install_dir.join("uplay_install.state")).ok()?;
    first_string_field(&state, 1)
}

/// Reconcile a recorded manifest id with `uplay_install.state`. When Ubisoft
/// Connect updates a CDN-installed folder itself, its state file carries the
/// newer manifest id while `ubi_direct_installs.json` still holds the old one.
pub(crate) fn synced_manifest_id(install_dir: &std::path::Path, recorded: &str) -> String {
    let recorded = recorded.trim();
    if let Some(connect_id) = read_connect_state_manifest_id(install_dir) {
        if recorded.is_empty() {
            return connect_id;
        }
        if !connect_id.eq_ignore_ascii_case(recorded) {
            let cache_path = install_dir.join(LOCAL_CACHE);
            let state_path = install_dir.join("uplay_install.state");
            let state_newer = match (
                std::fs::metadata(&state_path).and_then(|m| m.modified()),
                std::fs::metadata(&cache_path).and_then(|m| m.modified()),
            ) {
                (Ok(state_time), Ok(cache_time)) => state_time >= cache_time,
                (Ok(_), Err(_)) => true,
                _ => false,
            };
            if state_newer {
                return connect_id;
            }
        }
    }
    recorded.to_string()
}

fn read_local_cache(install_dir: &std::path::Path) -> Option<(Manifest, String)> {
    let text = std::fs::read_to_string(install_dir.join(LOCAL_CACHE)).ok()?;
    let cache: LocalCache = serde_json::from_str(&text).ok()?;
    if cache.manifest.files.is_empty() {
        return None;
    }
    Some((cache.manifest, cache.manifest_id))
}

fn inflate_connect_manifest(bytes: &[u8]) -> Option<Manifest> {
    let try_offset = |offset: usize| -> Option<Manifest> {
        let slice = bytes.get(offset..)?;
        let mut inflated = Vec::new();
        flate2::read::ZlibDecoder::new(slice)
            .read_to_end(&mut inflated)
            .ok()?;
        let manifest = parse_manifest(&inflated);
        (!manifest.files.is_empty()).then_some(manifest)
    };
    if bytes.len() > MANIFEST_HEADER {
        if let Some(manifest) = try_offset(MANIFEST_HEADER) {
            return Some(manifest);
        }
    }
    for (index, window) in bytes.windows(2).enumerate() {
        if index == MANIFEST_HEADER {
            continue;
        }
        if window[0] == 0x78 && matches!(window[1], 0x01 | 0x5e | 0x9c | 0xda) {
            if let Some(manifest) = try_offset(index) {
                return Some(manifest);
            }
        }
    }
    None
}

fn read_connect_manifest(install_dir: &std::path::Path) -> Result<(Manifest, String), String> {
    let path = install_dir.join("uplay_install.manifest");
    let bytes =
        std::fs::read(&path).map_err(|error| format!("reading {}: {error}", path.display()))?;
    let manifest = inflate_connect_manifest(&bytes)
        .ok_or_else(|| format!("{} has no valid zlib manifest body", path.display()))?;
    let manifest_id = read_connect_state_manifest_id(install_dir).unwrap_or_default();
    Ok((manifest, manifest_id))
}

/// Read the `uplay_install.manifest` an existing Connect install already has,
/// plus the manifest id from `uplay_install.state`. When Ubisoft Connect has
/// updated the folder since `efxlve_install.json` was written, Connect's newer
/// manifest wins over the stale launcher cache.
pub(crate) fn read_local_install(
    install_dir: &std::path::Path,
) -> Result<(Manifest, String), String> {
    if let Some(cached) = read_local_cache(install_dir) {
        let connect_manifest = install_dir.join("uplay_install.manifest");
        if connect_manifest.is_file() {
            let connect_state_differs = read_connect_state_manifest_id(install_dir)
                .map(|id| !id.eq_ignore_ascii_case(&cached.1))
                .unwrap_or(false);
            let connect_newer = match (
                std::fs::metadata(&connect_manifest).and_then(|m| m.modified()),
                std::fs::metadata(install_dir.join(LOCAL_CACHE)).and_then(|m| m.modified()),
            ) {
                (Ok(connect_time), Ok(cache_time)) => {
                    connect_time
                        .duration_since(cache_time)
                        .map(|delta| delta > std::time::Duration::from_secs(2))
                        .unwrap_or(false)
                        || (connect_state_differs && connect_time >= cache_time)
                }
                _ => false,
            };
            if connect_newer {
                if let Ok(fresh) = read_connect_manifest(install_dir) {
                    return Ok(fresh);
                }
            }
        }
        return Ok(cached);
    }
    read_connect_manifest(install_dir)
}

fn first_string_field(data: &[u8], target: u32) -> Option<String> {
    let mut found = None;
    for_each_field(
        data,
        |field, payload| {
            if field == target && found.is_none() {
                let value = String::from_utf8_lossy(payload).trim().to_string();
                if !value.is_empty() {
                    found = Some(value);
                }
            }
        },
        |_, _| {},
    );
    found
}

/// Fetch `url`, strip the CDN header, inflate the zlib body, and parse it.
pub(crate) async fn fetch_manifest(url: &str) -> Result<Manifest, String> {
    let bytes = reqwest::get(url)
        .await
        .map_err(|e| format!("fetching the Ubisoft manifest: {e}"))?
        .error_for_status()
        .map_err(|e| format!("Ubisoft manifest request failed: {e}"))?
        .bytes()
        .await
        .map_err(|e| format!("reading the Ubisoft manifest: {e}"))?;
    if bytes.len() <= MANIFEST_HEADER {
        return Err(format!("Ubisoft manifest is only {} bytes", bytes.len()));
    }
    let mut inflated = Vec::new();
    flate2::read::ZlibDecoder::new(&bytes[MANIFEST_HEADER..])
        .read_to_end(&mut inflated)
        .map_err(|e| format!("inflating the Ubisoft manifest: {e}"))?;
    let mut parsed = parse_manifest(&inflated);
    parsed.raw_bytes = bytes.to_vec();
    Ok(parsed)
}

/// The CDN shards slices into buckets keyed by a character derived from the
/// first byte of the uppercase-hex SHA-1, with its nibbles swapped. This is the
/// same lookup `ubisoft-demux` uses.
pub(crate) fn hash_path_char(hash_upper: &str) -> char {
    const BASE32: &[u8; 32] = b"0123456789abcdefghijklmnopqrstuv";
    let mut chars = hash_upper.chars();
    let first = chars.next().unwrap_or('0');
    let second = chars.next().unwrap_or('0');
    let swapped = format!("{second}{first}");
    let value = u8::from_str_radix(&swapped, 16).unwrap_or(0);
    let offset = (value / 16) as usize;
    let half = if value % 2 == 0 { 0 } else { 16 };
    BASE32[offset + half] as char
}

pub(crate) fn hex_upper(bytes: &[u8]) -> String {
    let mut out = String::with_capacity(bytes.len() * 2);
    for byte in bytes {
        out.push_str(&format!("{byte:02X}"));
    }
    out
}

/// Map a manifest-supplied path into `install_dir` without allowing a traversal,
/// absolute path, drive prefix or NUL byte.
pub(crate) fn safe_install_path(
    install_dir: &std::path::Path,
    raw_name: &str,
) -> Result<std::path::PathBuf, String> {
    if raw_name.trim().is_empty() {
        return Err("manifest entry has an empty file name".to_string());
    }
    if raw_name.contains('\0') {
        return Err("manifest path contains a NUL byte".to_string());
    }
    let unified = raw_name.replace('\\', "/");
    if unified.starts_with('/') {
        return Err(format!("manifest path is absolute: {raw_name:?}"));
    }
    let mut out = install_dir.to_path_buf();
    let mut depth = 0usize;
    for part in unified.split('/') {
        match part {
            "" | "." => continue,
            ".." => {
                return Err(format!(
                    "manifest path escapes the install dir: {raw_name:?}"
                ))
            }
            _ => {}
        }
        if part.ends_with(':') {
            return Err(format!("manifest path has a drive prefix: {raw_name:?}"));
        }
        if std::path::Path::new(part)
            .components()
            .any(|component| !matches!(component, std::path::Component::Normal(_)))
        {
            return Err(format!(
                "manifest path has a non-plain component: {raw_name:?}"
            ));
        }
        out.push(part);
        depth += 1;
    }
    if depth == 0 {
        return Err(format!(
            "manifest path resolves to the install dir: {raw_name:?}"
        ));
    }
    if !out.starts_with(install_dir) {
        return Err(format!(
            "manifest path escapes the install dir: {raw_name:?}"
        ));
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::proto::{push_bytes, push_varint_field};

    fn slice(size: u32, download_size: u32, download: &[u8]) -> Vec<u8> {
        let mut out = Vec::new();
        push_varint_field(&mut out, 1, u64::from(size));
        push_varint_field(&mut out, 2, u64::from(download_size));
        push_bytes(&mut out, 3, download);
        out
    }

    fn file(name: &str, size: u64, content: &[u8], slices: &[Vec<u8>]) -> Vec<u8> {
        let mut out = Vec::new();
        push_string_field(&mut out, 1, name);
        push_varint_field(&mut out, 2, size);
        push_varint_field(&mut out, 3, 0);
        push_bytes(&mut out, 4, content);
        for slice in slices {
            push_bytes(&mut out, 7, slice);
        }
        out
    }

    fn push_string_field(out: &mut Vec<u8>, field: u32, value: &str) {
        push_bytes(out, field, value.as_bytes());
    }

    #[test]
    fn reads_chunks_files_and_slice_hashes() {
        let one = file("Data\\level.pak", 8, &[0xAA], &[slice(8, 32, &[0xBB])]);
        let mut chunk = Vec::new();
        push_bytes(&mut chunk, 3, &one);
        let mut manifest = Vec::new();
        push_bytes(&mut manifest, 4, &chunk);
        push_varint_field(&mut manifest, 21, 3);
        let parsed = parse_manifest(&manifest);
        assert_eq!(parsed.compression_method, 3);
        assert_eq!(parsed.files.len(), 1);
        assert_eq!(parsed.files[0].name, "Data\\level.pak");
        assert_eq!(parsed.files[0].size, 8);
        assert_eq!(parsed.files[0].slices.len(), 1);
        assert_eq!(parsed.files[0].slices[0].size, 8);
        assert_eq!(parsed.files[0].slices[0].download_size, Some(32));
        assert_eq!(parsed.files[0].slices[0].download_sha1, vec![0xBB]);
        assert_eq!(parsed.files[0].slices[0].content_sha1, vec![0xAA]);
    }

    #[test]
    fn reads_an_installed_manifest_and_its_state_id() {
        use std::io::Write;

        let root =
            std::env::temp_dir().join(format!("efxlve-ubi-local-manifest-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();
        let one = file("bin\\game.exe", 4, &[0x11], &[slice(4, 8, &[0x22])]);
        let mut chunk = Vec::new();
        push_bytes(&mut chunk, 3, &one);
        let mut manifest_bytes = Vec::new();
        push_bytes(&mut manifest_bytes, 4, &chunk);
        push_varint_field(&mut manifest_bytes, 21, 3);
        let mut local = vec![0u8; 356];
        {
            let mut encoder =
                flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::default());
            encoder.write_all(&manifest_bytes).unwrap();
            local.extend_from_slice(&encoder.finish().unwrap());
        }
        std::fs::write(root.join("uplay_install.manifest"), local).unwrap();
        let mut state = Vec::new();
        push_string_field(&mut state, 1, "ABCDEF0123456789ABCDEF0123456789ABCDEF01");
        std::fs::write(root.join("uplay_install.state"), state).unwrap();

        let (manifest, id) = read_local_install(&root).expect("local manifest");
        assert_eq!(manifest.files.len(), 1);
        assert_eq!(manifest.files[0].name, "bin\\game.exe");
        assert_eq!(id, "ABCDEF0123456789ABCDEF0123456789ABCDEF01");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn a_launcher_cache_is_enough_for_an_offline_read() {
        let root =
            std::env::temp_dir().join(format!("efxlve-ubi-local-cache-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();
        let one = file("bin\\game.exe", 4, &[0x11], &[slice(4, 8, &[0x22])]);
        let mut chunk = Vec::new();
        push_bytes(&mut chunk, 3, &one);
        let mut bytes = Vec::new();
        push_bytes(&mut bytes, 4, &chunk);
        let manifest = parse_manifest(&bytes);
        write_local_cache(&root, &manifest, "CACHE123").unwrap();
        assert!(root.join("uplay_install.state").is_file());
        let (read, id) = read_local_install(&root).expect("cached manifest");
        assert_eq!(read, manifest);
        assert_eq!(id, "CACHE123");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn sidecar_path_keeps_existing_extension_so_sibling_pairs_never_collide() {
        let dir = std::path::Path::new(r"C:\Games\Watch_Dogs");
        assert_eq!(
            sidecar_path(&dir.join("patch.dat"), ".efxlve-old"),
            dir.join("patch.dat.efxlve-old")
        );
        assert_eq!(
            sidecar_path(&dir.join("patch.fat"), ".efxlve-old"),
            dir.join("patch.fat.efxlve-old")
        );
        assert_ne!(
            sidecar_path(&dir.join("patch.dat"), ".efxlve-part"),
            sidecar_path(&dir.join("patch.fat"), ".efxlve-part")
        );
    }

    #[test]
    fn connect_state_manifest_overrides_stale_cache_after_client_update() {
        use std::io::Write;

        let root =
            std::env::temp_dir().join(format!("efxlve-ubi-connect-sync-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();

        let old_file = file("game.exe", 4, &[0x11], &[slice(4, 4, &[0x11])]);
        let mut old_chunk = Vec::new();
        push_bytes(&mut old_chunk, 3, &old_file);
        let mut old_bytes = Vec::new();
        push_bytes(&mut old_bytes, 4, &old_chunk);
        write_local_cache(&root, &parse_manifest(&old_bytes), "OLD_MANIFEST").unwrap();

        // Simulate Ubisoft Connect writing a newer manifest and state file.
        let new_file = file("game.exe", 8, &[0x22], &[slice(8, 8, &[0x22])]);
        let mut new_chunk = Vec::new();
        push_bytes(&mut new_chunk, 3, &new_file);
        let mut new_bytes = Vec::new();
        push_bytes(&mut new_bytes, 4, &new_chunk);
        let mut raw = vec![0u8; 356];
        {
            let mut encoder =
                flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::default());
            encoder.write_all(&new_bytes).unwrap();
            raw.extend_from_slice(&encoder.finish().unwrap());
        }
        std::fs::write(root.join("uplay_install.manifest"), raw).unwrap();
        let mut state = Vec::new();
        push_string_field(&mut state, 1, "NEW_MANIFEST");
        std::fs::write(root.join("uplay_install.state"), state).unwrap();

        assert_eq!(synced_manifest_id(&root, "OLD_MANIFEST"), "NEW_MANIFEST");
        let (read, id) = read_local_install(&root).expect("connect updated manifest");
        assert_eq!(id, "NEW_MANIFEST");
        assert_eq!(read.files[0].size, 8);
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn records_chunk_ids_and_prefers_english_over_foreign_language_duplicates() {
        let de_file = file("localization.lang", 4, &[0xDE], &[slice(4, 4, &[0xDE])]);
        let en_file = file("localization.lang", 4, &[0xE1], &[slice(4, 4, &[0xE1])]);
        let ru_file = file("localization.lang", 4, &[0xBB], &[slice(4, 4, &[0xBB])]);

        let mut de_chunk = Vec::new();
        push_varint_field(&mut de_chunk, 1, 10);
        push_string_field(&mut de_chunk, 2, "de-DE");
        push_bytes(&mut de_chunk, 3, &de_file);

        let mut en_chunk = Vec::new();
        push_varint_field(&mut en_chunk, 1, 11);
        push_string_field(&mut en_chunk, 2, "en-US");
        push_bytes(&mut en_chunk, 3, &en_file);

        let mut ru_chunk = Vec::new();
        push_varint_field(&mut ru_chunk, 1, 12);
        push_string_field(&mut ru_chunk, 2, "ru-RU");
        push_bytes(&mut ru_chunk, 3, &ru_file);

        let mut manifest_bytes = Vec::new();
        push_bytes(&mut manifest_bytes, 4, &de_chunk);
        push_bytes(&mut manifest_bytes, 4, &en_chunk);
        push_bytes(&mut manifest_bytes, 4, &ru_chunk);

        let parsed = parse_manifest(&manifest_bytes);
        assert_eq!(parsed.chunk_ids, vec![10, 11, 12]);
        assert_eq!(parsed.files.len(), 1);
        assert_eq!(parsed.files[0].slices[0].content_sha1, vec![0xE1]);
    }

    #[test]
    #[ignore = "reads the installed Rainbow Six manifest"]
    fn live_reads_a_local_install_manifest() {
        let path = std::path::Path::new(
            r"C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\Tom Clancy's Rainbow Six Siege",
        );
        let (manifest, id) = read_local_install(path).expect("local manifest");
        println!(
            "files={} slices={} bytes={} manifest_id={id}",
            manifest.files.len(),
            manifest.total_slices(),
            manifest.total_bytes()
        );
        assert!(manifest.files.len() > 100);
        assert_eq!(id.len(), 40);
    }

    #[test]
    fn buckets_slices_like_the_cdn() {
        assert_eq!(hash_path_char("AB"), 'b');
        assert_eq!(hash_path_char("01"), '1');
        assert_eq!(hash_path_char("FF"), 'v');
    }

    #[test]
    fn refuses_manifest_traversal() {
        let root = std::path::Path::new(r"C:\Games\Ubi");
        assert!(safe_install_path(root, r"Data\level.pak").is_ok());
        assert!(safe_install_path(root, r"..\Windows\system32\evil.dll").is_err());
        assert!(safe_install_path(root, r"C:\Windows\evil.dll").is_err());
        assert!(safe_install_path(root, "/etc/passwd").is_err());
        assert!(safe_install_path(root, "Data\\..\\..\\evil.dll").is_err());
    }

    #[tokio::test]
    async fn fetches_a_cdn_manifest_with_the_fixed_header_and_zlib_body() {
        use std::io::Write;

        let one = file("bin\\game.exe", 4, &[0x11], &[slice(4, 8, &[0x22])]);
        let mut chunk = Vec::new();
        push_bytes(&mut chunk, 3, &one);
        let mut manifest_bytes = Vec::new();
        push_bytes(&mut manifest_bytes, 4, &chunk);
        push_varint_field(&mut manifest_bytes, 21, 3);

        let mut body = vec![0u8; 356];
        {
            let mut encoder =
                flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::default());
            encoder.write_all(&manifest_bytes).unwrap();
            body.extend_from_slice(&encoder.finish().unwrap());
        }

        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let address = listener.local_addr().unwrap();
        let server = tokio::spawn(async move {
            use tokio::io::{AsyncReadExt, AsyncWriteExt};
            let (mut socket, _) = listener.accept().await.unwrap();
            let mut request = vec![0u8; 4096];
            let _ = socket.read(&mut request).await.unwrap();
            let header = format!(
                "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                body.len()
            );
            socket.write_all(header.as_bytes()).await.unwrap();
            socket.write_all(&body).await.unwrap();
        });

        let manifest = fetch_manifest(&format!("http://{address}/manifest"))
            .await
            .expect("manifest fetch");
        server.await.unwrap();
        assert_eq!(manifest.files.len(), 1);
        assert_eq!(manifest.files[0].name, "bin\\game.exe");
        assert_eq!(manifest.compression_method, 3);
    }

    #[test]
    fn read_connect_manifest_ignores_zlib_magic_bytes_inside_signature_header() {
        use std::io::Write;

        let one = file("bin\\game.exe", 4, &[0x11], &[slice(4, 8, &[0x22])]);
        let mut chunk = Vec::new();
        push_bytes(&mut chunk, 3, &one);
        let mut manifest_bytes = Vec::new();
        push_bytes(&mut manifest_bytes, 4, &chunk);

        let mut body = vec![0u8; MANIFEST_HEADER];
        // Plant false-positive zlib headers inside the 356-byte signature prefix.
        body[12] = 0x78;
        body[13] = 0x9c;
        body[14] = 0xFF;
        body[80] = 0x78;
        body[81] = 0xda;
        let mut encoder =
            flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::default());
        encoder.write_all(&manifest_bytes).unwrap();
        body.extend_from_slice(&encoder.finish().unwrap());

        let parsed = inflate_connect_manifest(&body).expect("header-first inflation");
        assert_eq!(parsed.files.len(), 1);
        assert_eq!(parsed.files[0].name, "bin\\game.exe");
    }
}
