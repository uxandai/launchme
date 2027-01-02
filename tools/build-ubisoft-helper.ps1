# Build the standalone Windows helper and report the pins for the published file.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$manifest = Join-Path $root 'helpers\ubisoft\Cargo.toml'
$target = Join-Path $root 'build\temp\ubi-target'
$version = (Select-String -LiteralPath $manifest -Pattern '^version = "([0-9.]+)"').Matches[0].Groups[1].Value
if (!$version) { throw 'Missing helper version' }
cargo test --locked --manifest-path $manifest --target-dir $target
if ($LASTEXITCODE) { throw 'Helper tests failed' }
cargo build --release --locked --manifest-path $manifest --target-dir $target
if ($LASTEXITCODE) { throw 'Helper build failed' }
$file = Join-Path $root "build\launchme-ubisoft-$version.exe"
Copy-Item -LiteralPath (Join-Path $target 'release\launchme-ubisoft.exe') -Destination $file -Force
"launchme-ubisoft-$version.exe  $((Get-Item -LiteralPath $file).Length) bytes  SHA256 $((Get-FileHash -LiteralPath $file).Hash)"
