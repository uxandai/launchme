// SPDX-License-Identifier: GPL-3.0-or-later
// Windows and macOS counterpart of openbnet's backend::launch and model::plan_launch.
// OpenBNet owns product selection and metadata. No registry writes or account access.
#![cfg_attr(all(windows, not(test)), windows_subsystem = "windows")]

mod install;

use openbnet_core::{
    catalog::title_for_product,
    cdn::fetch_product_config,
    install::Install,
    product_config::ProductConfig,
    ribbit::{Region, Ribbit},
    transport::HttpTransport,
};
use std::path::{Path, PathBuf};
use std::process::Command;

const HELP: &str = "Launchme OpenBNet\n--play PRODUCT --root GAME_FOLDER\n--install PRODUCT --root GAME_FOLDER --locale LOCALE\n--check PRODUCT --root GAME_FOLDER\n--remove PRODUCT --root GAME_FOLDER\n\nBased on GloriousEggroll/openbnet\nhttps://github.com/GloriousEggroll/openbnet";
const INVALID: &str =
    "No matching active Battle.net installation. Refresh your library or check the game folder.";
const SERVICE: &str = "Could not read the public Battle.net build information. Check your connection or turn off OpenBNet in Launchme.";
const NO_WINE: &str = "The game needs the Wine command Launchme gives it. Start it from Launchme.";
const MISSING: &str = "The game executable is missing or outside its installation. Check the installation in Battle.net.";

fn installed(root: &Path, product: &str) -> Result<(PathBuf, Region), &'static str> {
    let (_, variant) = title_for_product(product).ok_or(INVALID)?;
    if variant.test || !root.is_absolute() {
        return Err(INVALID);
    }
    let root = root.canonicalize().map_err(|_| INVALID)?;
    let file = root.join(".build.info");
    if !file.is_file() || file.metadata().map_err(|_| INVALID)?.len() > 1024 * 1024 {
        return Err(INVALID);
    }
    let install = Install::detect(&root)
        .map_err(|_| INVALID)?
        .ok_or(INVALID)?;
    let build = install.build(product).filter(|b| b.active).ok_or(INVALID)?;
    let region = Region::ALL
        .into_iter()
        .find(|r| r.code().eq_ignore_ascii_case(&build.branch))
        .unwrap_or_default();
    Ok((root, region))
}

fn command(root: &Path, config: &ProductConfig) -> Result<Command, &'static str> {
    let binary = config.game().ok_or(MISSING)?;
    let exe = config
        .program_in(root, binary)
        .canonicalize()
        .map_err(|_| MISSING)?;
    if !exe.starts_with(root)
        || !exe.is_file()
        || !exe
            .extension()
            .is_some_and(|ext| ext.eq_ignore_ascii_case("exe"))
    {
        return Err(MISSING);
    }
    let mut launch = Command::new(&exe);
    launch
        .current_dir(exe.parent().ok_or(MISSING)?)
        .args(&binary.launch_arguments);
    Ok(launch)
}

// The game's command handed to `runner`, a command that ends in the program Launchme expected: the
// publisher's own choice of program and arguments replaces it. No runner: the command as it is.
fn through(game: Command, runner: &[std::ffi::OsString]) -> Result<Command, &'static str> {
    let Some((wine, words)) = runner.split_first() else {
        return if cfg!(windows) { Ok(game) } else { Err(NO_WINE) };
    };
    let expected = words
        .iter()
        .position(|word| {
            Path::new(word)
                .extension()
                .is_some_and(|ext| ext.eq_ignore_ascii_case("exe"))
        })
        .ok_or(NO_WINE)?;
    let mut launch = Command::new(wine);
    launch
        .args(&words[..expected])
        .arg(game.get_program())
        .args(game.get_args())
        .args(&words[expected + 1..]);
    if let Some(folder) = game.get_current_dir() {
        launch.current_dir(folder);
    }
    Ok(launch)
}

fn run() -> Result<(), &'static str> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    // macOS: after "--", the Wine command Launchme built for the game's program.
    let (args, runner) = match args.iter().position(|arg| arg == "--") {
        Some(at) => (&args[..at], &args[at + 1..]),
        None => (&args[..], &[][..]),
    };
    let [play, product, folder, path] = args else {
        return Err(HELP);
    };
    if play != "--play" || folder != "--root" {
        return Err(HELP);
    }
    let product = product.to_str().ok_or(INVALID)?;
    let (root, region) = installed(Path::new(path), product)?;
    let _playing = install::playing(&root, product)?;
    let transport = HttpTransport::new();
    let ribbit = Ribbit::new(transport.clone(), region);
    let version = ribbit.version(product).map_err(|_| SERVICE)?;
    let cdn = ribbit.cdn(product).map_err(|_| SERVICE)?;
    let config =
        fetch_product_config(&transport, &cdn, &version.product_config).map_err(|_| SERVICE)?;
    let mut game = through(command(&root, &config)?, runner)?
        .spawn().map_err(|_| MISSING)?;
    // Keep the process Launchme tracks alive while the game runs.
    game.wait()
        .map_err(|_| "Could not monitor the running game.")?;
    Ok(())
}

#[cfg(windows)]
fn show_error(reason: &str) {
    #[link(name = "user32")]
    unsafe extern "system" {
        fn MessageBoxW(
            owner: *mut std::ffi::c_void,
            text: *const u16,
            title: *const u16,
            flags: u32,
        ) -> i32;
    }
    let wide = |text: &str| text.encode_utf16().chain([0]).collect::<Vec<_>>();
    let title = wide("Launchme · OpenBNet");
    let text = wide(reason);
    // SAFETY: both UTF-16 buffers are null-terminated and live through the synchronous call.
    unsafe {
        MessageBoxW(std::ptr::null_mut(), text.as_ptr(), title.as_ptr(), 0x30);
    }
}

fn main() {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    if args
        .first()
        .is_some_and(|arg| arg == "--check" || arg == "--remove")
    {
        std::process::exit(install::manage(&args).err().unwrap_or(0));
    }
    if args.first().is_some_and(|arg| arg == "--install") {
        std::process::exit(install::run(&args).err().unwrap_or(0));
    }
    if let Err(reason) = run() {
        #[cfg(windows)]
        show_error(reason);
        #[cfg(not(windows))]
        eprintln!("{reason}");
        std::process::exit(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    #[test]
    fn native_plan() {
        let temp = std::env::temp_dir().join(format!("lm-openbnet-{}", std::process::id()));
        fs::create_dir_all(temp.join("Game Files")).unwrap();
        let info = temp.join(".build.info");
        fs::write(
            &info,
            "Branch!STRING:0|Active!DEC:1|Version!STRING:0|Product!STRING:0\neu|1|1.0|fenris\n",
        )
        .unwrap();
        let (root, region) = installed(&temp, "fenris").unwrap();
        assert_eq!(region, Region::Eu);
        assert!(installed(&temp, "wow").is_err());
        assert!(installed(&temp, "pro --play").is_err());
        let config = ProductConfig::parse(br#"{"all":{"config":{"product":"fenris"}},"platform":{"win":{"config":{"binaries":{"game":{"relative_path":"Game Files/Test.exe","launch_arguments":["-launch","two words"]}}}}}}"#).unwrap();
        assert!(command(&root, &config).is_err());
        fs::write(root.join("Game Files/Test.exe"), []).unwrap();
        let launch = command(&root, &config).unwrap();
        assert_eq!(
            launch.get_current_dir(),
            Some(root.join("Game Files").as_path())
        );
        assert_eq!(
            launch.get_args().collect::<Vec<_>>(),
            ["-launch", "two words"]
        );
        fs::write(
            &info,
            "Branch!STRING:0|Active!DEC:1|Product!STRING:0\neu|0|fenris\n",
        )
        .unwrap();
        let runner = ["/w/wine", "/g/Old.exe", "-user"].map(Into::into);
        let wine = through(launch, &runner).unwrap();
        assert_eq!(wine.get_program(), "/w/wine");
        assert_eq!(
            wine.get_args().skip(1).collect::<Vec<_>>(),
            ["-launch", "two words", "-user"]
        );
        assert!(installed(&root, "fenris").is_err());
        fs::remove_dir_all(&root).unwrap();
    }
}
