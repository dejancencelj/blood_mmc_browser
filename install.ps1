# Windows PowerShell 5.1 and PowerShell 7. Keep settings local when piped to iex.
& {
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'
    if ([Environment]::OSVersion.Platform -ne 'Win32NT' -or
        [Environment]::OSVersion.Version.Major -lt 10 -or
        ![Environment]::Is64BitOperatingSystem) {
        throw 'Pulse requires Windows 10 or 11 x64.'
    }

    $repo = 'dejancencelj/blood_mmc_browser'
    $package = 'Pulse-windows-x64.zip'
    $programs = Join-Path $env:LOCALAPPDATA 'Programs'
    $install = Join-Path $programs 'Pulse'
    $exe = Join-Path $install 'Pulse.exe'
    $marker = Join-Path $install '.pulse-release'
    $menu = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs'
    $shortcut = Join-Path $menu 'Pulse Browser.lnk'
    $work = Join-Path $programs ('.pulse-' + [guid]::NewGuid().ToString('N'))

    if ((Test-Path -LiteralPath $exe) -and !(Test-Path -LiteralPath $marker -PathType Leaf)) {
        throw "An unmanaged Pulse.exe already exists in $install. Move it before installing."
    }

    $oldProtocol = [Net.ServicePointManager]::SecurityProtocol
    try {
        if ($PSVersionTable.PSVersion.Major -lt 6) {
            [Net.ServicePointManager]::SecurityProtocol = $oldProtocol -bor [Net.SecurityProtocolType]::Tls12
        }
        Write-Host 'Checking for the latest Pulse release...'
        $release = Invoke-RestMethod -UseBasicParsing -Uri "https://api.github.com/repos/$repo/releases/latest"
        $asset = @($release.assets | Where-Object { $_.name -ceq $package -and $_.state -eq 'uploaded' })
        if ($asset.Count -ne 1 -or $asset[0].digest -notmatch '^sha256:[0-9a-f]{64}$') {
            throw "The latest release has no verifiable $package. See https://github.com/$repo/releases"
        }
        $tag = $release.tag_name
        $url = $asset[0].browser_download_url
        if (!$url.StartsWith("https://github.com/$repo/releases/download/", [StringComparison]::Ordinal)) {
            throw 'Unexpected Pulse download URL.'
        }

        $null = [IO.Directory]::CreateDirectory($work)
        $zip = Join-Path $work $package
        $stage = Join-Path $work 'unpacked'
        Write-Host "Downloading Pulse $tag..."
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip
        if ('sha256:' + (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $asset[0].digest) {
            throw 'The downloaded ZIP failed SHA-256 verification. Run the command again.'
        }
        Expand-Archive -LiteralPath $zip -DestinationPath $stage
        $newExe = Join-Path $stage 'Pulse.exe'
        if (!(Test-Path -LiteralPath $newExe -PathType Leaf) -or
            !(Test-Path -LiteralPath "$stage\README-sl.txt" -PathType Leaf) -or
            !(Test-Path -LiteralPath "$stage\licenses" -PathType Container)) {
            throw 'The Pulse package is incomplete.'
        }

        $exists = Test-Path -LiteralPath $exe -PathType Leaf
        $replace = $exists -and ((Get-FileHash -LiteralPath $exe).Hash -ne (Get-FileHash -LiteralPath $newExe).Hash)
        if ($replace -and (Get-Process -Name Pulse -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe })) {
            throw 'Close Pulse and run the same command again to update.'
        }
        $null = [IO.Directory]::CreateDirectory("$install\licenses")
        Copy-Item -LiteralPath "$stage\README-sl.txt" -Destination $install -Force
        Get-ChildItem -LiteralPath "$stage\licenses" -File | Copy-Item -Destination "$install\licenses" -Force
        if ($replace) {
            # Keep the existing executable in place until the replacement succeeds.
            [IO.File]::Replace($newExe, $exe, (Join-Path $work 'previous.exe'))
        } elseif (!$exists) {
            [IO.File]::Move($newExe, $exe)
        }
        Set-Content -LiteralPath $marker -Value $tag -Encoding ASCII

        $null = [IO.Directory]::CreateDirectory($menu)
        $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
        $link.TargetPath = $exe
        $link.WorkingDirectory = $install
        $link.IconLocation = "$exe,0"
        $link.Description = 'Pulse Browser'
        $link.Save()
        Write-Host "Pulse $tag is ready. Open Pulse Browser from the Start menu."
        Write-Host $exe
    } finally {
        if ($PSVersionTable.PSVersion.Major -lt 6) {
            [Net.ServicePointManager]::SecurityProtocol = $oldProtocol
        }
        if (Test-Path -LiteralPath $work) {
            $temp = Get-Item -LiteralPath $work -Force
            if ($temp.Parent.FullName -eq [IO.Path]::GetFullPath($programs) -and
                $temp.Name -match '^\.pulse-[a-f0-9]{32}$' -and !($temp.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                Remove-Item -LiteralPath $temp.FullName -Recurse -Force
            }
        }
    }
}
