# Run after windows/build.ps1. Use the real ZIP and a disposable user directory.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$installer = Join-Path $root 'install.ps1'
$archive = Join-Path $root 'Pulse-windows-x64.zip'
$expected = (Get-FileHash -LiteralPath "$root\build\release\Pulse.exe").Hash
$version = (Get-Item -LiteralPath "$root\build\release\Pulse.exe").VersionInfo.ProductVersion
if ($version -notmatch '^(\d{2})(\d{2})(\d{2})\+([1-9]\d*)$') { throw 'Expected YYMMDD+N' }
$numericVersion = [version]::new($Matches[1], $Matches[2], $Matches[3], $Matches[4])
$tag = "v$version"
$validDigest = 'sha256:' + (Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant()
$fixture = @{ digest = $validDigest; zip = $archive }
$build = (Get-Item -LiteralPath "$root\build").FullName
$testRoot = Join-Path $build ("install test " + [guid]::NewGuid().ToString('N'))
$local = $env:LOCALAPPDATA
$roaming = $env:APPDATA
$initialProtocol = [Net.ServicePointManager]::SecurityProtocol

function Invoke-RestMethod([string]$Uri, [switch]$UseBasicParsing) {
    if ($Uri -ne 'https://api.github.com/repos/dejancencelj/blood_mmc_browser/releases/latest') {
        throw "Unexpected API request $Uri"
    }
    return @{ tag_name = $tag; assets = @(@{
        name = 'Pulse-windows-x64.zip'
        state = 'uploaded'
        digest = $fixture.digest
        browser_download_url = "https://github.com/dejancencelj/blood_mmc_browser/releases/download/$([uri]::EscapeDataString($tag))/Pulse-windows-x64.zip"
    }) }
}

function Invoke-WebRequest([string]$Uri, [string]$OutFile, [switch]$UseBasicParsing) {
    if ($Uri -notlike 'https://github.com/dejancencelj/blood_mmc_browser/releases/download/*/Pulse-windows-x64.zip') {
        throw "Unexpected archive request $Uri"
    }
    Copy-Item -LiteralPath $fixture.zip -Destination $OutFile
}

try {
    $env:LOCALAPPDATA = Join-Path $testRoot 'Local'
    $env:APPDATA = Join-Path $testRoot 'Roaming'
    $profileDir = Join-Path $env:LOCALAPPDATA 'Pulse\WebView2'
    $null = [IO.Directory]::CreateDirectory($profileDir)
    Set-Content -LiteralPath "$profileDir\probe.txt" -Value 'preserved'
    $target = Join-Path $env:LOCALAPPDATA 'Programs\Pulse'
    $app = Join-Path $target 'Pulse.exe'
    $lnk = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\Pulse Browser.lnk'
    & $installer
    if ((Get-FileHash -LiteralPath $app).Hash -ne $expected) { throw 'Incorrect installed executable' }
    if ((Get-Content -LiteralPath "$target\.pulse-release") -cne $tag) { throw 'Incorrect installed tag' }
    $info = (Get-Item -LiteralPath $app).VersionInfo
    if ($info.FileVersion -cne $version -or $info.ProductVersion -cne $version -or
        $info.FileVersionRaw -ne $numericVersion -or $info.ProductVersionRaw -ne $numericVersion) {
        throw 'Incorrect daily build metadata'
    }
    if ((Get-Content -LiteralPath "$target\README-sl.txt" -TotalCount 1) -cne "Pulse $version") {
        throw 'Incorrect version in ZIP instructions'
    }
    if (!(Test-Path -LiteralPath "$target\licenses\Blood-LICENSE.txt")) { throw 'Missing license' }
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($lnk)
    if ($shortcut.TargetPath -ne $app) { throw 'Missing or incorrect Start menu shortcut' }
    Write-Output 'PASS fresh installation and shortcut'

    & $installer
    Set-Content -LiteralPath $app -Value 'prior executable'
    $fixture.digest = 'sha256:' + ('0' * 64)
    try {
        & $installer
        throw 'Corrupt download was accepted'
    } catch {
        if ($_.Exception.Message -notlike '*failed SHA-256 verification*') { throw }
    }
    if ((Get-Content -LiteralPath $app) -ne 'prior executable') { throw 'Failure changed the installation' }
    Write-Output 'PASS rejected mismatched SHA-256 without replacing existing app'

    $fixture.digest = $validDigest
    & $installer
    if ((Get-FileHash -LiteralPath $app).Hash -ne $expected) { throw 'Update failed' }
    if ((Get-Content -LiteralPath "$profileDir\probe.txt") -ne 'preserved') { throw 'Profile changed' }
    if (Get-ChildItem -LiteralPath "$env:LOCALAPPDATA\Programs" -Force -Filter '.pulse-*') { throw 'Staging files left behind' }
    if ([Net.ServicePointManager]::SecurityProtocol -ne $initialProtocol) { throw 'TLS settings changed' }
    Write-Output 'PASS repeat install, update, profile preservation and cleanup'
} finally {
    $env:LOCALAPPDATA = $local
    $env:APPDATA = $roaming
    $testDir = Get-Item -LiteralPath $testRoot -ErrorAction SilentlyContinue
    if ($testDir -and $testDir.Parent.FullName -eq $build -and $testDir.Name -match '^install test [a-f0-9]{32}$' -and
        !($testDir.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $testDir.FullName -Recurse -Force
    }
}
