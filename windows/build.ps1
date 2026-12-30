#requires -Version 7.0
# Run with pwsh -File windows/build.ps1 [-Smoke]. No system-wide installation.
# Requires Visual Studio C++ Build Tools, a Windows SDK, Python 3 and 7-Zip (for LLVM).
param([switch]$Smoke)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build'
$project = Join-Path $build 'win'
$out = Join-Path $build 'release'
$archive = Join-Path $build 'Pulse-windows-x64.zip'
$null = New-Item -ItemType Directory -Force -Path "$project\lib", "$out\licenses"

function Get-PulseDependency($name, $url, $hash) {
    $file = Join-Path $build $name
    if (!(Test-Path -LiteralPath $file)) {
        curl.exe --fail --silent --show-error --location --retry 2 -o $file $url
        if ($LASTEXITCODE) { throw "Download failed for $name" }
    }
    if ((Get-FileHash -LiteralPath $file).Hash -ne $hash) { throw "SHA-256 mismatch for $name" }
    return $file
}

$sodium = Get-PulseDependency 'libsodium-1.0.23.zip' 'https://download.libsodium.org/libsodium/releases/libsodium-1.0.23-msvc.zip' '99500269599821142EC2391EE5B455C3B2A376B22A8230A5BA7E0DA5443E5669'
$sodiumDir = "$build\sodium-1.0.23\libsodium"
if (!(Test-Path "$sodiumDir\x64\Release\v143\static\libsodium.lib")) {
    Expand-Archive -LiteralPath $sodium -DestinationPath "$build\sodium-1.0.23" -Force
}
$license = Get-PulseDependency 'sodium-LICENSE.txt' 'https://raw.githubusercontent.com/jedisct1/libsodium/1.0.23-RELEASE/LICENSE' '508A76D186356C0DD807A670EF510964F8724557024796A2C426C6C0E19AB683'
Copy-Item -LiteralPath $license -Destination "$out\licenses"
$bloodVersion = '0.0.28'
$bloodDir = Join-Path $build "blood-$bloodVersion"
if (!(Test-Path -LiteralPath "$bloodDir\bin\blood.exe")) {
    $name = "blood-$bloodVersion-windows-x86_64.zip"
    $file = Get-PulseDependency $name "https://github.com/anomalyco/blood/releases/download/v$bloodVersion/$name" '096AB95093B94792736121437F43F5EED7A240D14030196C126DB79DD1F6AA0B'
    Expand-Archive -LiteralPath $file -DestinationPath $bloodDir -Force
}
if (!(Test-Path "$build\webview2\build\native\x64\WebView2LoaderStatic.lib")) {
    $file = Get-PulseDependency 'webview2.zip' 'https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4402.50/microsoft.web.webview2.1.0.4402.50.nupkg' 'CE932A5FC2E49A050839434EEC3D31F8FF0B7CB8E2FFCC79CB541B256F4B1F2B'
    Expand-Archive -LiteralPath $file -DestinationPath "$build\webview2" -Force
}
if (!(Test-Path "$build\llvm\bin\clang.exe") -or !(Test-Path "$build\llvm\bin\lld-link.exe")) {
    $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe'
    if (!(Test-Path $sevenZip)) { $sevenZip = (Get-Command 7z.exe).Source }
    $file = Get-PulseDependency 'llvm.exe' 'https://github.com/llvm/llvm-project/releases/download/llvmorg-19.1.7/LLVM-19.1.7-win64.exe' 'F19AE5BC4823AC69EC01DC2DED503EC80A04AD2208DDA1595D1F0413C148EF90'
    & $sevenZip x $file "-o$build\llvm" -y bin\clang.exe bin\lld-link.exe bin\llvm-ar.exe bin\llvm-lib.exe bin\llvm-rc.exe
    if ($LASTEXITCODE) { throw 'LLVM extraction failed' }
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio C++ Build Tools (x64) required' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
cmd.exe /d /c "call `"$vcvars`" >nul && set" | ForEach-Object {
    if ($_ -match '^(PATH|LIB|LIBPATH|INCLUDE|WindowsSdkDir|WindowsSDKVersion|VCToolsInstallDir|VCINSTALLDIR)=(.*)$') {
        [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
    }
}
if ($LASTEXITCODE) { throw 'Could not load x64 build tools' }
$env:PATH = "$bloodDir\bin;$build\llvm\bin;$env:PATH"
$env:BLOOD_CPU = 'x86-64'
# Blood requires its cache outside the Git checkout. Keep its default or the user's override.
Copy-Item -LiteralPath "$root\Pulse\main.blood", "$root\Pulse\history.blood", "$PSScriptRoot\desktop.blood", "$PSScriptRoot\package.blood" -Destination $project
Copy-Item -LiteralPath "$PSScriptRoot\Pulse.ico" -Destination $project
# Embed the game covers so a new tab never has to fetch its artwork.
Get-ChildItem -LiteralPath "$root\Pulse\games" -File -Filter '*.jpg' | ForEach-Object {
    if ($_.BaseName -cnotmatch '^[a-z0-9_]+$') { throw "Invalid game artwork name: $($_.Name)" }
    "static const unsigned char cover_$($_.BaseName)[] = {"
    $bytes = [IO.File]::ReadAllBytes($_.FullName)
    for ($i = 0; $i -lt $bytes.Length; $i += 256) {
        ($bytes[$i..([Math]::Min($i+255, $bytes.Length-1))] -join ',') + ','
    }
    '};'
} | Set-Content -Encoding ascii "$project\game-covers.h"
Copy-Item -LiteralPath "$build\webview2\build\native\x64\WebView2LoaderStatic.lib" -Destination "$project\lib"
Copy-Item -LiteralPath "$sodiumDir\x64\Release\v143\static\libsodium.lib" -Destination "$project\lib"

# Keep the network filter available when Pulse.exe is copied on its own.
[string[]]$domains = Get-Content -LiteralPath "$PSScriptRoot\ad-domains.txt","$PSScriptRoot\desktop-ads.txt"
if (!$domains.Count -or ($domains -cnotmatch '^[a-z0-9-]+(?:\.[a-z0-9-]+)+$')) { throw 'Invalid ad domain list' }
[Array]::Sort($domains, [StringComparer]::Ordinal)
$domains | ForEach-Object { 'L"' + $_ + '",' } | Set-Content -Encoding ascii "$project\ad-domains.inc"

Push-Location $project
try {
    $version = python "$root\Pulse\build_version.py" pulse-version.h
    if ($LASTEXITCODE) { throw 'Pulse build numbering failed' }
    Write-Host "Building Pulse $version (Blood $bloodVersion)"
    rc.exe /nologo /I "$project" /fo version.res "$PSScriptRoot\version.rc"
    if ($LASTEXITCODE) { throw 'Version resource compilation failed' }
    cl.exe /nologo /MT /O2 /W4 "$PSScriptRoot\stamp.c" version.res /Fe:stamp.exe
    if ($LASTEXITCODE) { throw 'Version helper compilation failed' }
    cl.exe /nologo /MT /c /O2 /std:c11 /utf-8 /W4 /DSODIUM_STATIC "/I$sodiumDir\include" "$root\Pulse\vault.c" "$root\Pulse\state.c"
    if ($LASTEXITCODE) { throw 'Vault compilation failed' }
    if ($Smoke) {
        cl.exe /nologo /MT /O2 /std:c11 /utf-8 /W4 /DSODIUM_STATIC /DPULSE_VAULT_TEST "/I$sodiumDir\include" "/I$root\Pulse" "$root\tests\vault_test.c" "$root\Pulse\vault.c" /Fo"$build\" /Fe"$build\vault_test.exe" lib\libsodium.lib winsqlite3.lib bcrypt.lib advapi32.lib
        if ($LASTEXITCODE) { throw 'Vault test compilation failed' }
        & "$build\vault_test.exe" "$build\vault-test-$([guid]::NewGuid()).db"
        if ($LASTEXITCODE) { throw 'Vault tests failed' }
    }
    cl.exe /nologo /MT /c /O2 /EHsc /std:c++17 /utf-8 /W4 "/I$project" "/I$root\Pulse" "/I$build\webview2\build\native\include" "$PSScriptRoot\window.cpp" "$PSScriptRoot\webview.cpp" "$PSScriptRoot\adblock.cpp" "$PSScriptRoot\history.cpp" "$PSScriptRoot\passwords.cpp" "$PSScriptRoot\tools.cpp" "$PSScriptRoot\network.cpp"
    if ($LASTEXITCODE) { throw 'Native compilation failed' }
    lib.exe /nologo /out:lib\nativepulse.lib window.obj webview.obj adblock.obj history.obj vault.obj passwords.obj state.obj tools.obj network.obj
    if ($LASTEXITCODE) { throw 'Native library failed' }
    blood check
    if ($LASTEXITCODE) { throw 'Blood check failed' }
    blood lint
    if ($LASTEXITCODE) { throw 'Blood lint failed' }
    blood test
    if ($LASTEXITCODE) { throw 'Blood tests failed' }
    blood build --release --opt 3 --lto thin -o Pulse.exe
    if ($LASTEXITCODE) { throw 'Blood build failed' }
    Copy-Item -LiteralPath .\Pulse.exe -Destination $out
    & .\stamp.exe "$out\Pulse.exe"
    if ($LASTEXITCODE) { throw 'Could not set Pulse version' }
    $info = (Get-Item -LiteralPath "$out\Pulse.exe").VersionInfo
    if ($info.FileVersion -ne $version -or $info.ProductVersion -ne $version) {
        throw "Expected Pulse $version, got $($info.ProductVersion)"
    }
} finally {
    Pop-Location
}

$instructions = Get-Content -LiteralPath "$PSScriptRoot\README-sl.txt" -Raw
"Pulse $version" + [Environment]::NewLine + $instructions |
    Set-Content -LiteralPath "$out\README-sl.txt" -NoNewline -Encoding utf8
Copy-Item -LiteralPath "$PSScriptRoot\AdAway-NOTICE.txt" -Destination "$out\licenses"
Copy-Item -LiteralPath "$build\webview2\LICENSE.txt" -Destination "$out\licenses\WebView2-LICENSE.txt"
Copy-Item -LiteralPath "$build\webview2\NOTICE.txt" -Destination "$out\licenses\WebView2-NOTICE.txt"
Copy-Item -LiteralPath "$bloodDir\LICENSE" -Destination "$out\licenses\Blood-LICENSE.txt"
Copy-Item -LiteralPath "$bloodDir\THIRD-PARTY-NOTICES.md","$bloodDir\UNICODE-LICENSE.txt" -Destination "$out\licenses"
Compress-Archive -LiteralPath "$out\Pulse.exe", "$out\README-sl.txt", "$out\licenses" -DestinationPath $archive -Force
if ($Smoke) {
    $test = Join-Path $build 'unpacked'
    Expand-Archive -LiteralPath $archive -DestinationPath $test -Force
    if ((Get-FileHash "$test\Pulse.exe").Hash -ne (Get-FileHash "$out\Pulse.exe").Hash) {
        throw 'Packaged executable differs from release'
    }
    python -u "$PSScriptRoot\smoke.py" "$test\Pulse.exe"
    if ($LASTEXITCODE) { throw 'Browser smoke test failed' }
}
Copy-Item -LiteralPath $archive -Destination $root
# Keep a runnable copy separate from the build staging area even if both browsers are open.
$destination = $out
foreach ($folder in 'Pulse-windows-x64', 'Pulse-windows-x64-AdBlock', 'build\Pulse-windows-x64') {
    $target = Join-Path $root $folder
    if (Get-Process -Name Pulse -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$target\Pulse.exe" }) { continue }
    $null = New-Item -ItemType Directory -Force -Path "$target\licenses"
    try {
        Copy-Item -LiteralPath "$out\Pulse.exe" -Destination "$target\Pulse.exe"
    } catch [System.IO.IOException] {
        if (($_.Exception.HResult -band 0xffff) -ne 32) { throw }
        continue
    }
    Copy-Item -LiteralPath "$out\README-sl.txt" -Destination $target
    Copy-Item -Path "$out\licenses\*" -Destination "$target\licenses"
    $destination = $target
    break
}
Get-FileHash -LiteralPath "$destination\Pulse.exe", "$root\Pulse-windows-x64.zip" | Format-List Path,Hash
