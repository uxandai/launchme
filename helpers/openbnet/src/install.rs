// SPDX-License-Identifier: GPL-3.0-or-later
use super::*;
use openbnet_install::{Job, Order, State};
use std::fs::{self, File, OpenOptions};
use std::sync::Arc;
use std::time::Duration;

const PAUSED: i32 = 2;
const STORAGE: i32 = 3;
const INVALID_REQUEST: i32 = 4;
const NETWORK: i32 = 5;

// A junction or symbolic link (FILE_ATTRIBUTE_REPARSE_POINT on Windows).
fn redirects(info: &fs::Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        info.file_attributes() & 0x400 != 0
    }
    #[cfg(not(windows))]
    info.file_type().is_symlink()
}

fn lock(path: PathBuf) -> Result<File, i32> {
    let file = OpenOptions::new()
        .create(true)
        .truncate(false)
        .read(true)
        .write(true)
        .open(path)
        .map_err(|_| STORAGE)?;
    file.try_lock().map_err(|_| INVALID_REQUEST)?;
    Ok(file)
}

pub(super) fn playing(root: &Path, product: &str) -> Result<Option<File>, &'static str> {
    if !root.join(".launchme-owner").is_file() {
        return Ok(None);
    }
    let guard = lock(root.join(".launchme-play.lock"))
        .map_err(|_| "OpenBNet is finalizing the installation. Try again shortly.")?;
    if root.join(".launchme-incomplete").exists()
        && fs::read(root.join(".launchme-ready")).ok().as_deref() != Some(product.as_bytes())
    {
        return Err("The startup files are not ready yet.");
    }
    Ok(Some(guard))
}

fn prepare(root: &Path, product: &str) -> Result<File, i32> {
    let (_, variant) = title_for_product(product).ok_or(INVALID_REQUEST)?;
    if variant.test
        || openbnet_core::classic::find(product).is_some()
        || !root.is_absolute()
        || root.file_name() != Some(std::ffi::OsStr::new(&format!("OpenBNet-{product}")))
    {
        return Err(INVALID_REQUEST);
    }
    fs::create_dir_all(root).map_err(|_| STORAGE)?;
    if redirects(&root.symlink_metadata().map_err(|_| STORAGE)?) {
        return Err(STORAGE);
    }
    let owner = root.join(".launchme-owner");
    if fs::read_dir(root).map_err(|_| STORAGE)?.next().is_none() {
        use std::io::Write;
        let mut marker = File::create_new(&owner).map_err(|_| STORAGE)?;
        marker.write_all(product.as_bytes()).map_err(|_| STORAGE)?;
    } else if fs::read(&owner).ok().as_deref() != Some(product.as_bytes()) {
        return Err(STORAGE);
    }
    let guard = lock(root.join(".launchme-install.lock"))?;
    let _playing = lock(root.join(".launchme-play.lock"))?;
    let _ = fs::remove_file(root.join(".launchme-pause"));
    fs::write(root.join(".launchme-incomplete"), product).map_err(|_| STORAGE)?;
    Ok(guard)
}

pub(super) fn run(args: &[std::ffi::OsString]) -> Result<(), i32> {
    let [_, product, folder, path, language, locale] = args else {
        return Err(INVALID_REQUEST);
    };
    if folder != "--root" || language != "--locale" {
        return Err(INVALID_REQUEST);
    }
    let product = product.to_str().ok_or(INVALID_REQUEST)?;
    let locale = locale.to_str().ok_or(INVALID_REQUEST)?;
    if !matches!(locale, "enUS" | "plPL" | "frFR" | "deDE" | "esES" | "ptBR") {
        return Err(INVALID_REQUEST);
    }
    let root = Path::new(path);
    let _guard = prepare(root, product)?;
    eprintln!("started");
    let order = Order {
        product: product.to_string(),
        root: root.to_owned(),
        locale: locale.to_string(),
        region: if matches!(locale, "enUS" | "ptBR") {
            Region::Us
        } else {
            Region::Eu
        },
        languages: None,
        packs: None,
        ahead: false,
    };
    let job = Job::start(order, Arc::new(HttpTransport::new()));
    let mut previous = None;
    loop {
        if root.join(".launchme-pause").is_file() {
            job.pause();
        }
        let p = job.progress();
        let kind = match p.state {
            State::Done => {
                installed(root, product).map_err(|_| INVALID_REQUEST)?;
                fs::remove_file(root.join(".launchme-incomplete")).map_err(|_| STORAGE)?;
                return Ok(());
            }
            State::Paused => return Err(PAUSED),
            State::Failed(reason) => {
                return Err(
                    if reason.starts_with("There is not enough space")
                        || reason.starts_with("Could not write")
                    {
                        STORAGE
                    } else if reason.contains("is running") || reason.contains("incomplete") {
                        INVALID_REQUEST
                    } else {
                        NETWORK
                    },
                );
            }
            State::Preparing => {
                std::thread::sleep(Duration::from_millis(150));
                continue;
            }
            State::Finishing => "finish",
            State::Downloading if root.join(".launchme-ready").is_file() => {
                if root.join(".launchme-waiting").is_file() {
                    "waiting"
                } else {
                    "ready"
                }
            }
            State::Downloading => "download",
        };
        let report = (kind, p.downloaded.min(p.download_total), p.download_total);
        if previous != Some(report) {
            eprintln!("{kind} {} {}", report.1, report.2);
            previous = Some(report);
        }
        std::thread::sleep(Duration::from_millis(250));
    }
}

// Check a managed game's build against the current public version. Removal uses the
// publisher's product-specific list and leaves other files alone.
pub(super) fn manage(args: &[std::ffi::OsString]) -> Result<(), i32> {
    let [action, product, flag, path] = args else {
        return Err(INVALID_REQUEST);
    };
    if flag != "--root" {
        return Err(INVALID_REQUEST);
    }
    let product = product.to_str().ok_or(INVALID_REQUEST)?;
    let root = Path::new(path);
    if root.file_name() != Some(std::ffi::OsStr::new(&format!("OpenBNet-{product}")))
        || fs::read(root.join(".launchme-owner")).ok().as_deref() != Some(product.as_bytes())
        || root.join(".launchme-incomplete").exists()
    {
        return Err(INVALID_REQUEST);
    }
    let (_, region) = installed(root, product).map_err(|_| INVALID_REQUEST)?;
    let transport = HttpTransport::new();
    if action == "--check" {
        let local = Install::detect(root)
            .ok()
            .flatten()
            .ok_or(INVALID_REQUEST)?;
        let build = local.build(product).ok_or(INVALID_REQUEST)?;
        let current = Ribbit::new(transport, region)
            .version(product)
            .map_err(|_| NETWORK)?;
        return if current.build_config == build.build_key {
            Ok(())
        } else {
            Err(10)
        };
    }
    if action != "--remove" {
        return Err(INVALID_REQUEST);
    }
    let guard = lock(root.join(".launchme-install.lock"))?;
    let game = lock(root.join(".launchme-play.lock"))?;
    // Junctions, including those in a path to a named file, must never redirect removal.
    check_tree(root)?;
    openbnet_install::remove::remove(root, product, region, &transport).map_err(|_| STORAGE)?;
    fs::remove_file(root.join(".launchme-owner")).map_err(|_| STORAGE)?;
    drop(game);
    drop(guard);
    for marker in [
        ".launchme-install.lock",
        ".launchme-play.lock",
        ".launchme-pause",
        ".launchme-executable",
    ] {
        let _ = fs::remove_file(root.join(marker));
    }
    let _ = fs::remove_dir(root);
    Ok(())
}

fn check_tree(root: &Path) -> Result<(), i32> {
    let mut pending = vec![root.to_owned()];
    while let Some(path) = pending.pop() {
        if redirects(&path.symlink_metadata().map_err(|_| STORAGE)?) {
            return Err(STORAGE);
        }
        for item in fs::read_dir(path).map_err(|_| STORAGE)? {
            let item = item.map_err(|_| STORAGE)?;
            let info = item.metadata().map_err(|_| STORAGE)?;
            if redirects(&info) {
                return Err(STORAGE);
            }
            if info.is_dir() {
                pending.push(item.path());
            }
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_own_folders_and_confirmed_play() {
        let root = std::env::temp_dir()
            .join(format!("lm-install-{}", std::process::id()))
            .join("OpenBNet-wow");
        fs::create_dir_all(&root).unwrap();
        fs::write(root.join("mine"), b"x").unwrap();
        assert!(prepare(&root, "wow").is_err());
        assert_eq!(fs::read(root.join("mine")).unwrap(), b"x");
        fs::remove_file(root.join("mine")).unwrap();
        assert!(prepare(&root, "wowt").is_err());
        assert!(prepare(&root, "fenris").is_err());
        let job = prepare(&root, "wow").unwrap();
        for action in ["--remove", "--check"] {
            assert_eq!(
                manage(&[
                    action.into(),
                    "wow".into(),
                    "--root".into(),
                    root.clone().into_os_string()
                ]),
                Err(INVALID_REQUEST)
            );
        }
        assert!(prepare(&root, "wow").is_err());
        assert!(playing(&root, "wow").is_err());
        fs::write(root.join(".launchme-ready"), "wow").unwrap();
        let game = playing(&root, "wow").unwrap();
        assert!(playing(&root, "wow").is_err());
        drop(game);
        drop(job);
        drop(prepare(&root, "wow").unwrap());
        fs::remove_dir_all(root.parent().unwrap()).unwrap();
    }
}
