# Run in a child scope, including when invoked with irm | iex.
& {
    param([string] $InstallDir, [switch] $Force)
    $ErrorActionPreference = 'Stop'
    $repo = 'https://github.com/lantasmatic/pash'
    $color = -not ($env:NO_COLOR -or $env:TERM -eq 'dumb' -or [Console]::IsOutputRedirected)

    function Say($Text, $Foreground) {
        if ($color -and $Foreground) {
            Write-Host "  $Text" -ForegroundColor $Foreground
        } else {
            Write-Host "  $Text"
        }
    }

    function Check-Destination {
        if (Test-Path -LiteralPath $dest) {
            $item = Get-Item -Force -LiteralPath $dest
            if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Choose a regular directory: $dest"
            }
            if (Get-ChildItem -Force -LiteralPath $dest | Select-Object -First 1) {
                $inventory = Get-Item -Force -LiteralPath (Join-Path $dest 'pash-files.txt') -ErrorAction SilentlyContinue
                if (!$inventory -or $inventory.PSIsContainer -or ($inventory.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    throw "$dest is not empty. Choose a new folder if the Pash inventory is missing."
                }
                if (Test-Path -LiteralPath (Join-Path $dest '.pash-update')) {
                    throw 'Update already running or interrupted. See the recovery instructions in README.md.'
                }
                return $true
            }
        }
        return $false
    }

    function Download($Url, $File) {
        $ProgressPreference = 'SilentlyContinue'
        try {
            Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $File
        } catch {
            throw "Could not download $Url. $($_.Exception.Message)"
        }
    }

    # Some Windows PowerShell sessions cannot resolve Get-FileHash.
    function Get-ArchiveHash($File) {
        $sha256 = [System.Security.Cryptography.SHA256]::Create()
        $stream = $null
        try {
            $stream = [IO.File]::OpenRead($File)
            return [BitConverter]::ToString($sha256.ComputeHash($stream)).Replace('-', '')
        } finally {
            if ($stream) { $stream.Dispose() }
            $sha256.Dispose()
        }
    }

    function Show-Path {
        $exe = Join-Path $dest 'pash.exe'
        $found = Get-Command pash -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found -and $found.Path -eq $exe) {
            Say '[OK] Pash is on PATH. Run pash to get started.' Green
            return
        }
        Say ("Run & '{0}' to get started." -f $exe.Replace("'", "''")) Cyan
        if ($found) {
            Say "! Another pash takes precedence: $($found.Definition)" Yellow
        } else {
            Say '! Pash is not on PATH.' Yellow
        }
        if ($dest.Contains(';')) {
            Say "Choose a directory without ';' to add it to PATH." Yellow
            return
        }
        Say "Add $dest to your user Path in Environment Variables, or run in PowerShell:"
        Say ("  `$dir = '{0}'" -f $dest.Replace("'", "''")) Cyan
        Say '  $old = [Environment]::GetEnvironmentVariable("Path", "User")' Cyan
        Say '  $new = @($dir) + @($old -split ";" | Where-Object { $_ -and $_ -ne $dir })' Cyan
        Say '  [Environment]::SetEnvironmentVariable("Path", ($new -join ";"), "User")' Cyan
        Say 'Open a new terminal for the change to take effect.'
        if ($found) {
            Say 'If a system Path entry still takes precedence, use the full path above.'
        }
    }

    Say '>> Pash  /  Portable installer' Cyan
    Say '! This installs a portable copy in one folder. Windows supports only portable builds.' Yellow
    Say "For system-wide installs on Linux or macOS, build from source: $repo#build-from-source"
    $machine = $env:PROCESSOR_ARCHITEW6432
    if (!$machine) { $machine = $env:PROCESSOR_ARCHITECTURE }
    $arch = switch ($machine) {
        'AMD64' { 'x64' }
        'ARM64' { 'arm64' }
        default { throw "Unsupported architecture: $machine" }
    }
    Say "Platform     windows / $arch"

    if (!$PSBoundParameters.ContainsKey('InstallDir')) {
        if ([Console]::IsInputRedirected -or ![Environment]::UserInteractive) {
            throw 'No terminal. Specify the destination with -InstallDir C:\path\to\pash'
        }
        $InstallDir = Join-Path $PWD 'pash'
        Say "Destination  $InstallDir"
        $answer = Read-Host '  ? Use the default installation directory? [Y/n]'
        if ($answer -in 'n', 'no') {
            $InstallDir = Read-Host '  ? Installation directory'
        } elseif ($answer -notin '', 'y', 'yes') {
            throw 'Expected yes or no.'
        }
    }
    if ([string]::IsNullOrWhiteSpace($InstallDir)) { throw 'Specify a nonempty directory path.' }
    $dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($InstallDir)
    if ($dest.Length -gt [IO.Path]::GetPathRoot($dest).Length) { $dest = $dest.TrimEnd('\', '/') }
    $parent = [IO.Directory]::GetParent($dest)
    if (!$parent) { throw 'Choose a directory below the drive root.' }
    $reinstall = Check-Destination
    if ($reinstall -and !$Force) {
        if ([Console]::IsInputRedirected -or ![Environment]::UserInteractive) {
            throw "Use 'pash update' or specify -Force to reinstall in $dest."
        }
        $answer = Read-Host "  ? Replace Pash package files in $dest, including local changes? [y/N]"
        if ($answer -notin 'y', 'yes') { throw 'Installation cancelled.' }
    }
    $work = Join-Path $parent.FullName ('.pash-install.' + [Guid]::NewGuid())
    [void][IO.Directory]::CreateDirectory($work)
    try {
        $sums = Join-Path $work 'SHA256SUMS'
        Download "$repo/releases/latest/download/SHA256SUMS" $sums
        $pattern = "^([a-f0-9]{64})\s+(pash-(\d+\.\d+\.\d+)-windows-$arch\.zip)$"
        $entries = @(Select-String -LiteralPath $sums -Pattern $pattern)
        if ($entries.Count -ne 1) { throw "No unique release for windows / $arch. See $repo/releases/latest" }
        $groups = $entries[0].Matches[0].Groups
        $archive = $groups[2].Value
        $version = $groups[3].Value
        $zip = Join-Path $work $archive
        Say ">> Downloading $archive" Cyan
        Download "$repo/releases/download/v$version/$archive" $zip
        if ((Get-ArchiveHash $zip) -ne $groups[1].Value) {
            throw 'SHA-256 checksum mismatch.'
        }
        Say '[OK] Verified checksum' Green
        Expand-Archive -LiteralPath $zip -DestinationPath $work
        $root = Join-Path $work ([IO.Path]::GetFileNameWithoutExtension($archive))
        foreach ($file in 'pash.exe', 'pash-files.txt') {
            if (!(Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) {
                throw "Incomplete portable release. Missing $file."
            }
        }
        if ((Check-Destination) -ne $reinstall) { throw 'Destination changed during download.' }
        if ($reinstall) {
            $update = Join-Path $dest '.pash-update'
            $helper = Join-Path $update 'pash-updater.exe'
            $source = Get-Item -Force -LiteralPath (Join-Path $root 'pash-updater.exe')
            if ($source.PSIsContainer -or ($source.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw 'Invalid portable updater.'
            }
            [void](New-Item -ItemType Directory -Path $update)
            try {
                [IO.File]::Copy($source.FullName, $helper)
                [IO.Directory]::Move($root, (Join-Path $update 'new'))
            } catch {
                Remove-Item -LiteralPath $update -Recurse -Force
                throw
            }
            # No running pash parent. The helper owns the lock and recovery journal.
            & $helper --install $version 0
            if ($LASTEXITCODE -ne 0) { throw 'Cannot reinstall Pash. See README.md for recovery.' }
        } elseif ([IO.Directory]::Exists($dest)) {
            Get-ChildItem -LiteralPath $root -Force | Move-Item -Destination $dest
        } else {
            [IO.Directory]::Move($root, $dest)
        }
    } finally {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
    Say "[OK] Installed Pash v$version in $dest" Green
    Show-Path
} @args
