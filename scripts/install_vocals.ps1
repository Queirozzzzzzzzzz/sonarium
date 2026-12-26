<#
.SYNOPSIS
  Installs the optional vocal engines. Sonarium itself never uses the network; this script is the only part that downloads.
.DESCRIPTION
  Packs: cpu, vulkan, cuda (how to calculate) and kokoro, soulx, soulx-f16 (models). Every file is checked against a pinned
  SHA-256 checksum. Interrupted downloads continue where they stopped. Files go to %APPDATA%\Sonarium\vocals,
  or to the folder in the environment variable SONARIUM_VOCALS, which Sonarium reads as well.
.EXAMPLE
  scripts\install_vocals.ps1                       # cpu, vulkan, kokoro and soulx (about 1.4 GB)
  scripts\install_vocals.ps1 cpu,cuda,kokoro,soulx # for an NVIDIA graphics card (about 2.2 GB)
  scripts\install_vocals.ps1 -List                 # what there is and what is installed
  scripts\install_vocals.ps1 -From D:\Downloads    # without network: takes the files from a folder
  scripts\install_vocals.ps1 soulx-f16 -Remove
#>
param(
    [Parameter(Position = 0)] [string[]] $Pack = @('cpu', 'vulkan', 'kokoro', 'soulx'),
    [string] $From,
    [switch] $List,
    [switch] $Remove
)
$ErrorActionPreference = 'Stop'
$catalogueFile = @("$PSScriptRoot\vocals.json", "$PSScriptRoot\..\assets\vocals\catalogue.json") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $catalogueFile) { throw 'The list of files, vocals.json, is missing beside this script.' }
$catalogue = Get-Content $catalogueFile -Raw -Encoding UTF8 | ConvertFrom-Json
$data = if ($env:SONARIUM_DATA) { $env:SONARIUM_DATA } else { "$env:APPDATA\Sonarium" }
$root = if ($env:SONARIUM_VOCALS) { $env:SONARIUM_VOCALS } else { Join-Path $data 'vocals' }
$packs = @($catalogue.runtimes) + @($catalogue.models)

function Test-Runtime($p) { $null -ne $p.PSObject.Properties['backend'] }
function Test-Installed($p) {
    if (Test-Runtime $p) {
        $mark = "$root\runtime\$($p.folder)\installed.txt"
        return (Test-Path $mark) -and ((Get-Content $mark -Raw).Trim() -eq $p.files[-1].sha256)
    }
    $file = "$root\models\$($p.files[0].name)"
    return (Test-Path $file) -and ((Get-Item $file).Length -eq $p.files[0].bytes)
}
function Test-Checksum($path, $file) {
    return (Test-Path $path) -and ((Get-Item $path).Length -eq $file.bytes) -and ((Get-FileHash $path -Algorithm SHA256).Hash -eq $file.sha256)
}
function Get-Pack($file, $folder) {
    New-Item -ItemType Directory -Force $folder | Out-Null
    $target = Join-Path $folder $file.name
    if (Test-Checksum $target $file) { return $target }
    if ($From) {
        $source = Join-Path $From $file.name
        if (-not (Test-Path $source)) { throw "$($file.name) is not in $From. It comes from $($file.url)" }
        if (-not (Test-Checksum $source $file)) { throw "$source is damaged or another version: its checksum is wrong." }
        Copy-Item $source $target
        return $target
    }
    $partial = "$target.part"
    if ((Test-Path $partial) -and (Get-Item $partial).Length -ge $file.bytes) { Remove-Item $partial }
    Write-Host ("Downloading {0} ({1:N0} MB)" -f $file.name, ($file.bytes / 1MB))
    $ErrorActionPreference = 'Continue' # curl reports its progress as if it were errors; in this function only
    & "$env:SystemRoot\System32\curl.exe" --location --fail --progress-bar --retry 5 --continue-at - --output $partial $file.url
    if ($LASTEXITCODE) { throw "The download of $($file.name) stopped. Run the script again to continue it." }
    if (-not (Test-Checksum $partial $file)) { Remove-Item $partial; throw "$($file.name) has a wrong checksum and was deleted." }
    Move-Item -Force $partial $target
    return $target
}

if ($List) {
    $packs | ForEach-Object {
        [pscustomobject] @{ Pack = $_.id; Name = $_.name; MB = [math]::Round(($_.files | Measure-Object bytes -Sum).Sum / 1MB)
                            Installed = if (Test-Installed $_) { 'yes' } else { '' }; Licence = $_.licence }
    } | Format-Table -AutoSize -Wrap
    Write-Host "Folder: $root"
    return
}
foreach ($id in ($Pack -split ',')) { # "powershell -File" passes a list as one text
    if ($packs.id -notcontains $id) { throw "There is no pack '$id'. There is: $($packs.id -join ', ')" }
}
foreach ($p in ($packs | Where-Object { ($Pack -split ',') -contains $_.id })) {
    $runtime = Test-Runtime $p
    if ($Remove) {
        $path = if ($runtime) { "$root\runtime\$($p.folder)" } else { "$root\models\$($p.files[0].name)" }
        if (Test-Path $path) { Remove-Item -Recurse -Force $path; Write-Host "Removed $($p.name)" }
        continue
    }
    if (Test-Installed $p) { Write-Host "$($p.name): already installed"; continue }
    if (-not $runtime) {
        Get-Pack $p.files[0] "$root\models" | Out-Null
    } else {
        $folder = "$root\runtime\$($p.folder)"
        New-Item -ItemType Directory -Force $folder | Out-Null
        foreach ($file in $p.files) {
            $zip = Get-Pack $file "$root\download"
            & "$env:SystemRoot\System32\tar.exe" -x -f $zip -C $folder
            if ($LASTEXITCODE) { throw "Could not unpack $zip" }
            Remove-Item $zip
        }
        # The CUDA libraries come in a package of their own and must lie beside the program library
        Get-ChildItem $folder -Recurse -Filter *.dll | Where-Object { $_.DirectoryName -ne "$folder\libs" } | Move-Item -Destination "$folder\libs" -Force
        Set-Content "$folder\installed.txt" $p.files[-1].sha256 -Encoding ascii
    }
    Write-Host "Installed $($p.name)"
}
