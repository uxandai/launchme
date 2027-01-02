//! Windows helper for player-initiated downloads. Process arguments and stdout
//! contain no account secrets. The main process owns cancellation via its job.
#![allow(dead_code)]
mod account;
mod codec;
mod install;
mod manifest;
mod proto;
mod wire;
use futures::StreamExt;
use serde_json::json;
use sha1::{Digest, Sha1};
use std::{
    fs,
    io::{Read, Write},
    os::windows::fs::MetadataExt,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

fn http() -> Result<reqwest::Client, u32> {
    reqwest::Client::builder()
        .https_only(true)
        .redirect(reqwest::redirect::Policy::none())
        .timeout(Duration::from_secs(90))
        .build()
        .map_err(|_| 1)
}
fn save(path: &Path, bytes: &[u8]) -> Result<(), u32> {
    let mut tmp = tempfile::NamedTempFile::new_in(path.parent().ok_or(5u32)?).map_err(|_| 5u32)?;
    tmp.write_all(bytes).map_err(|_| 5u32)?;
    tmp.persist(path).map_err(|_| 5u32)?;
    Ok(())
}
fn product_name(game: &codec::OwnedGame) -> String {
    for line in game.configuration.lines() {
        if let Some(value) = line.trim().strip_prefix("name:") {
            let name = value.trim().trim_matches(['\'', '"']);
            if !name.is_empty() && !name.starts_with(['{', '$', '[']) {
                return name.chars().take(180).collect();
            }
        }
    }
    format!("Ubisoft {}", game.product_id)
}

fn destination(root: &Path, raw: &str) -> Result<PathBuf, u32> {
    let path = manifest::safe_install_path(root, raw).map_err(|_| 5u32)?;
    let mut current = root.to_owned();
    for piece in path.strip_prefix(root).map_err(|_| 5u32)?.iter() {
        let name = piece.to_str().ok_or(5u32)?;
        let stem = name
            .split('.')
            .next()
            .unwrap_or("")
            .trim()
            .to_ascii_uppercase();
        if name.contains(':')
            || name.ends_with(['.', ' '])
            || name.to_ascii_lowercase().starts_with(".launchme-")
            || matches!(stem.as_str(), "CON" | "NUL" | "PRN" | "AUX")
            || (stem.starts_with("COM") || stem.starts_with("LPT"))
                && stem.len() == 4
                && stem.as_bytes()[3].is_ascii_digit()
        {
            return Err(5);
        }
        current.push(piece);
        match current.symlink_metadata() {
            Ok(m) if m.file_attributes() & 0x400 != 0 => return Err(5),
            Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(5),
            _ => {}
        }
    }
    Ok(path)
}

fn validate(file: &manifest::ManifestFile) -> Result<(), u32> {
    let mut total = 0u64;
    for s in &file.slices {
        if s.size == 0 || s.size > 64 * 1024 * 1024 || s.content_sha1.len() != 20 {
            return Err(4);
        }
        total += s.size as u64;
    }
    if total != file.size {
        return Err(4);
    }
    Ok(())
}

fn matches_data(content: &[u8], s: &manifest::ManifestSlice) -> bool {
    content.len() == s.size as usize && Sha1::digest(content)[..] == s.content_sha1[..]
}
fn good(path: &Path, file: &manifest::ManifestFile) -> bool {
    let Ok(mut f) = fs::File::open(path) else {
        return false;
    };
    if f.metadata().map(|m| m.len()).ok() != Some(file.size) {
        return false;
    }
    let mut buf = Vec::new();
    for s in &file.slices {
        buf.resize(s.size as usize, 0);
        if f.read_exact(&mut buf).is_err() || !matches_data(&buf, s) {
            return false;
        }
    }
    true
}

async fn transfer(
    root: &Path,
    folder: &Path,
    game: &codec::OwnedGame,
    demux: &mut wire::Demux,
    limit: u64,
) -> Result<(), u32> {
    let id = game.product_id;
    let build = if game.latest_manifest.is_empty() {
        demux
            .latest_manifests(&[id])
            .await
            .map_err(|_| 1u32)?
            .remove(&id)
            .ok_or(4u32)?
    } else {
        game.latest_manifest.clone()
    };
    if build.is_empty()
        || !build
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'-')
    {
        return Err(4);
    }
    let grant = demux.ownership_token(id).await.map_err(|_| 4u32)?;
    let mut service = demux.download_service(&grant).await.map_err(|_| 1u32)?;
    let urls = install::sign_paths(
        demux,
        &mut service,
        id,
        &[format!("manifests/{build}.manifest")],
    )
    .await
    .map_err(|_| 1u32)?;
    let url = urls
        .first()
        .filter(|s| s.starts_with("https://"))
        .ok_or(4u32)?;
    let m = manifest::fetch_manifest(url).await.map_err(|_| 1u32)?;
    let total = m.total_bytes();
    if total == 0 || !folder.is_absolute() || folder.parent().is_none() {
        return Err(4);
    }
    let marker = folder.join(".launchme-ubisoft");
    fs::create_dir_all(folder).map_err(|_| 5u32)?;
    if folder
        .symlink_metadata()
        .map_err(|_| 5u32)?
        .file_attributes()
        & 0x400
        != 0
    {
        return Err(5);
    }
    if fs::read_dir(folder).map_err(|_| 5u32)?.next().is_none() {
        save(&marker, id.to_string().as_bytes())?;
    } else if fs::read_to_string(&marker).ok() != Some(id.to_string()) {
        return Err(5);
    }
    let mut exe = None;
    for f in &m.files {
        destination(folder, &f.name)?;
        if !f.is_dir {
            validate(f)?;
        }
        let lower = f.name.to_ascii_lowercase();
        if lower.ends_with(".exe")
            && ![
                "setup",
                "unins",
                "redist",
                "crash",
                "helper",
                "prereq",
                "easyanticheat",
                "installer",
            ]
            .iter()
            .any(|k| lower.contains(k))
            && exe.is_none_or(|e: &manifest::ManifestFile| e.size < f.size)
        {
            exe = Some(f)
        }
    }
    let exe = exe.ok_or(4u32)?;
    let layout = install::detect_layout(demux, &mut service, id, &m.files).await;
    let client = http()?;
    let mut done = 0u64;
    let mut report = Instant::now();
    let mut bytes = 0u64;
    let start = Instant::now();
    println!("0 {total}");
    for file in &m.files {
        let path = destination(folder, &file.name)?;
        if file.is_dir {
            fs::create_dir_all(path).map_err(|_| 5u32)?;
            continue;
        }
        if good(&path, file) {
            done += file.size;
            continue;
        }
        let parent = path.parent().ok_or(5u32)?;
        fs::create_dir_all(parent).map_err(|_| 5u32)?;
        let mut output = tempfile::Builder::new()
            .prefix(".launchme-")
            .tempfile_in(parent)
            .map_err(|_| 5u32)?;
        let mut prior = fs::File::open(&path).ok();
        for batch in file.slices.chunks(16) {
            let mut chunks = Vec::new();
            let mut paths = Vec::new();
            for s in batch {
                let mut buf = vec![0; s.size as usize];
                let ok = prior
                    .as_mut()
                    .is_some_and(|p| p.read_exact(&mut buf).is_ok())
                    && matches_data(&buf, s);
                if !ok {
                    paths.push(install::slice_path(layout, &install::hash_for_slice(s)))
                }
                chunks.push(if ok { Some(buf) } else { None });
            }
            let mut urls = install::sign_paths(demux, &mut service, id, &paths)
                .await
                .map_err(|_| 1u32)?
                .into_iter();
            let pulls = batch.iter().zip(chunks).map(|(slice, local)| {
                let url = if local.is_none() { urls.next() } else { None };
                let http = &client;
                let method = m.compression_method;
                async move {
                    if let Some(data) = local {
                        return Ok((data, 0u64));
                    }
                    let url = url.filter(|v| v.starts_with("https://")).ok_or(4u32)?;
                    let buf = install::fetch_slice(http, &url, slice, method, "game", 0)
                        .await
                        .map_err(|_| 1u32)?;
                    if !matches_data(&buf, slice) {
                        return Err(4u32);
                    }
                    Ok((buf, slice.download_size.unwrap_or(slice.size) as u64))
                }
            });
            let mut stream = futures::stream::iter(pulls).buffered(4);
            while let Some(chunk) = stream.next().await {
                let (buf, n) = chunk?;
                bytes += n;
                if limit > 0 {
                    let delay =
                        Duration::from_secs_f64(bytes as f64 / (limit as f64 * 1_000_000.0));
                    tokio::time::sleep(delay.saturating_sub(start.elapsed())).await;
                }
                output.write_all(&buf).map_err(|_| 5u32)?;
                done += buf.len() as u64;
                if report.elapsed() >= Duration::from_millis(250) {
                    println!("{done} {total}");
                    report = Instant::now();
                }
            }
        }
        drop(prior);
        output.persist(&path).map_err(|_| 5u32)?;
    }
    let dest = root.join("installed");
    fs::create_dir_all(&dest).map_err(|_| 5u32)?;
    let relative = destination(folder, &exe.name)?
        .strip_prefix(folder)
        .map_err(|_| 5u32)?
        .to_owned();
    let record = json!({"id":id.to_string(),"name":product_name(game),"folder":folder,"exe":relative,"build":build});
    save(
        &dest.join(format!("{id}.json")),
        record.to_string().as_bytes(),
    )?;
    println!("{total} {total}");
    Ok(())
}

async fn run() -> Result<(), u32> {
    let mut args = std::env::args_os().skip(1);
    let root = PathBuf::from(args.next().ok_or(5u32)?);
    let op = args.next().ok_or(5u32)?;
    if !root.is_absolute() || (op != "login" && op != "refresh" && op != "install") {
        return Err(5);
    }
    if account::running() {
        return Err(2);
    }
    fs::create_dir_all(&root).map_err(|_| 5u32)?;
    let session = if op == "login" {
        account::login().await?
    } else {
        account::load(&root)?
    };
    if account::running() {
        return Err(2);
    }
    let mut demux = tokio::time::timeout(
        Duration::from_secs(60),
        wire::Demux::connect(&session.ticket, &session.session_id),
    )
    .await
    .map_err(|_| 1u32)?
    .map_err(|_| 3u32)?;
    let games = demux.owned_games().await.map_err(|_| 1u32)?;
    if op == "install" {
        let id = args
            .next()
            .ok_or(4u32)?
            .to_string_lossy()
            .parse::<u32>()
            .map_err(|_| 4u32)?;
        let folder = PathBuf::from(args.next().ok_or(5u32)?);
        let limit = args
            .next()
            .and_then(|v| v.to_string_lossy().parse().ok())
            .unwrap_or(0);
        let game = games
            .iter()
            .find(|g| g.owned && g.product_type == 0 && g.product_id == id)
            .ok_or(4u32)?;
        transfer(&root, &folder, game, &mut demux, limit).await?;
    } else {
        let catalog:Vec<_>=games.iter().filter(|g|g.owned&&g.product_id!=0&&g.product_type==0)
            .map(|g|json!({"id":g.product_id.to_string(),"name":product_name(g),"build":g.latest_manifest})).collect();
        if op == "login" {
            account::save(&root, &session)?;
        }
        save(
            &root.join("games.json"),
            serde_json::to_string(&catalog)
                .map_err(|_| 5u32)?
                .as_bytes(),
        )?;
    }
    Ok(())
}
#[tokio::main(worker_threads = 2)]
async fn main() {
    if let Err(code) = run().await {
        std::process::exit(code as i32)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejects_windows_aliases() {
        let folder = tempfile::tempdir().unwrap();
        for bad in [
            "../bad",
            "bad:stream",
            "dir/CON.txt",
            "nul",
            "a/.launchme-ubisoft",
            "C:\\escape",
            "game.",
        ] {
            assert!(destination(folder.path(), bad).is_err());
        }
        assert!(destination(folder.path(), "bin\\game.exe").is_ok());
    }
    #[test]
    fn detect_same_size_corruption() {
        let folder = tempfile::tempdir().unwrap();
        let data = b"owned game";
        let chunk = manifest::ManifestSlice {
            content_sha1: Sha1::digest(data).to_vec(),
            size: data.len() as _,
            ..Default::default()
        };
        let f = manifest::ManifestFile {
            size: data.len() as _,
            slices: vec![chunk],
            ..Default::default()
        };
        let path = folder.path().join("file");
        save(&path, data).unwrap();
        assert!(good(&path, &f));
        save(&path, b"owned GAME").unwrap();
        assert!(!good(&path, &f));
    }
}
