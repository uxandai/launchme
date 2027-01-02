//! Interactive Ubisoft sign-in. Launchme supplies each field over the private stdin pipe.
//! The short-lived session is scoped to this Windows user. No Connect profile access.
use serde::{Deserialize, Serialize};
use std::{
    fs,
    path::Path,
    ptr::{null, null_mut},
};
use windows_sys::Win32::{
    Foundation::*, Security::Cryptography::*, System::Diagnostics::ToolHelp::*,
};
use zeroize::Zeroizing;

// Public client identifier used by Efxlve's Ubisoft integration.
const UBI_APP_ID: &str = "f68a4bb5-608a-4ff2-8123-be8ef797e0a6";

#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Session {
    pub ticket: String,
    pub session_id: String,
}

pub fn running() -> bool {
    unsafe {
        let handle = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if handle == INVALID_HANDLE_VALUE {
            return true;
        }
        let mut row: PROCESSENTRY32W = std::mem::zeroed();
        row.dwSize = std::mem::size_of_val(&row) as _;
        let mut ok = Process32FirstW(handle, &mut row);
        let mut found = ok == 0;
        while ok != 0 {
            let name = String::from_utf16_lossy(&row.szExeFile).to_ascii_lowercase();
            if matches!(
                name.trim_end_matches('\0'),
                "upc.exe" | "ubisoftconnect.exe" | "ubisoftgamelauncher.exe"
            ) {
                found = true;
                break;
            }
            ok = Process32NextW(handle, &mut row);
        }
        CloseHandle(handle);
        found
    }
}
// No command-line secrets. Reject incomplete, empty and oversized lines.
fn read_field(reader: impl std::io::BufRead) -> Result<Zeroizing<String>, u32> {
    use std::io::BufRead;
    let mut line = Zeroizing::new(String::with_capacity(2048));
    reader.take(2048).read_line(&mut line).map_err(|_| 7u32)?;
    if line.pop() != Some('\n') || line.is_empty() || line.contains(['\r', '\0']) {
        return Err(7);
    }
    Ok(line)
}
fn field() -> Result<Zeroizing<String>, u32> {
    read_field(std::io::stdin().lock())
}
#[test]
fn login_fields_are_bounded_and_preserve_spaces() {
    assert_eq!(
        read_field(&b"  sample  \n"[..]).unwrap().as_str(),
        "  sample  "
    );
    for line in [
        "",
        "\n",
        "truncated",
        "a\rb\n",
        "a\0b\n",
        &("x".repeat(2048) + "\n"),
    ] {
        assert!(read_field(line.as_bytes()).is_err());
    }
}

pub async fn login() -> Result<Session, u32> {
    let client = super::http()?;
    let request = || {
        client
            .post("https://public-ubiservices.ubi.com/v3/profiles/sessions")
            .header("Ubi-AppId", UBI_APP_ID)
            .header("Ubi-RequestedPlatformType", "uplay")
            .json(&serde_json::json!({"rememberMe":false}))
    };
    let user = field()?;
    let pass = field()?;
    if running() {
        return Err(2);
    }
    let start = request().basic_auth(user.as_str(), Some(pass.as_str()));
    drop(pass);
    let response = |req: reqwest::RequestBuilder| async move {
        let r = req.send().await.map_err(|_| 1u32)?;
        if !r.status().is_success() {
            return Err(3);
        }
        r.json::<serde_json::Value>().await.map_err(|_| 3u32)
    };
    let mut data = response(start).await?;
    if let Some(challenge) = data["twoFactorAuthenticationTicket"]
        .as_str()
        .filter(|s| !s.is_empty())
    {
        use std::io::Write;
        println!("2fa");
        std::io::stdout().flush().map_err(|_| 7u32)?;
        let code = field()?;
        if running() {
            return Err(2);
        }
        data = response(
            request()
                .header("Authorization", format!("Ubi_2fa_v1 t={challenge}"))
                .header("Ubi-2FACode", code.trim()),
        )
        .await?;
    }
    serde_json::from_value(data).map_err(|_| 3)
}

fn protect(src: &mut [u8], save: bool) -> Result<Zeroizing<Vec<u8>>, u32> {
    let input = CRYPT_INTEGER_BLOB {
        cbData: src.len() as _,
        pbData: src.as_mut_ptr(),
    };
    unsafe {
        let mut out: CRYPT_INTEGER_BLOB = std::mem::zeroed();
        let ok = if save {
            CryptProtectData(
                &input,
                null(),
                null(),
                null_mut(),
                null(),
                CRYPTPROTECT_UI_FORBIDDEN,
                &mut out,
            )
        } else {
            CryptUnprotectData(
                &input,
                null_mut(),
                null(),
                null_mut(),
                null(),
                CRYPTPROTECT_UI_FORBIDDEN,
                &mut out,
            )
        };
        if ok == 0 || out.pbData.is_null() {
            return Err(3);
        }
        let raw = std::slice::from_raw_parts_mut(out.pbData, out.cbData as usize);
        let result = Zeroizing::new(raw.to_vec());
        zeroize::Zeroize::zeroize(raw);
        LocalFree(out.pbData.cast());
        Ok(result)
    }
}
pub fn load(root: &Path) -> Result<Session, u32> {
    let mut file = fs::read(root.join("session.bin")).map_err(|_| 3u32)?;
    serde_json::from_slice(&protect(&mut file, false)?).map_err(|_| 3)
}
pub fn save(root: &Path, s: &Session) -> Result<(), u32> {
    let mut raw = Zeroizing::new(serde_json::to_vec(s).map_err(|_| 3u32)?);
    let blob = protect(&mut raw, true)?;
    super::save(&root.join("session.bin"), &blob)
}
