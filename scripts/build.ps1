<#
.SYNOPSIS
  Builds Sonarium with the Visual Studio 2022 (Build Tools) compiler, CMake and Ninja.
.EXAMPLE
  scripts\build.ps1 -Test            # build and run the tests
  scripts\build.ps1 -Package         # build, test and create dist\Sonarium-<version>-win64.zip
#>
param(
    [ValidateSet('Release', 'Debug', 'Asan')] [string] $Config = 'Release',
    [string[]] $Target = @(),
    [switch] $Test,
    [switch] $Package,
    [switch] $Clean
)
$ErrorActionPreference = 'Continue' # native tools may write warnings to stderr
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root "build\$($Config.ToLower())"

if (-not $env:VSCMD_VER) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio 2022 Build Tools with the C++ workload are required.' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio installation with the C++ tools was found.' }
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
    }
    $tools = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
    $env:PATH = "$tools\CMake\bin;$tools\Ninja;$env:PATH"
}

if ($Clean -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }
if (-not (Test-Path "$build\build.ninja")) {
    $type = if ($Config -eq 'Debug') { 'Debug' } else { 'Release' }
    $asan = if ($Config -eq 'Asan') { 'ON' } else { 'OFF' }
    cmake -S $root -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$type" "-DSONARIUM_ASAN=$asan"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$args = @('--build', $build)
if ($Target) { $args += '--target'; $args += $Target }
cmake @args
if ($LASTEXITCODE) { exit $LASTEXITCODE }

if ($Test -or $Package) {
    ctest --test-dir $build --output-on-failure --parallel 6
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
if ($Package) {
    $version = (Select-String -Path "$root\CMakeLists.txt" -Pattern 'project\(Sonarium VERSION ([\d.]+)').Matches[0].Groups[1].Value
    $dist = Join-Path $root 'dist'
    $stage = Join-Path $dist "Sonarium-$version"
    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    New-Item -ItemType Directory -Force $stage | Out-Null
    Copy-Item "$build\Sonarium_artefacts\Release\Sonarium.exe", "$build\SonariumCli_artefacts\Release\SonariumCli.exe" $stage
    Copy-Item "$root\README.md", "$root\LICENSE" $stage
    Copy-Item "$root\docs" $stage -Recurse # the README links to it
    Copy-Item "$root\scripts\install_vocals.ps1" $stage
    Copy-Item "$root\assets\vocals\catalogue.json" "$stage\vocals.json" # what that script installs
    New-Item -ItemType Directory -Force "$stage\licences" | Out-Null
    Copy-Item "$root\assets\vocals\cmudict-LICENSE.txt" "$stage\licences"
    Copy-Item "$root\third_party\audiocpp\LICENSE" "$stage\licences\audiocpp-LICENSE.txt"
    $zip = Join-Path $dist "Sonarium-$version-win64.zip"
    if (Test-Path $zip) { Remove-Item -Force $zip }
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $dist "Sonarium-$version" # Compress-Archive writes backslashes, which some programs refuse
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    Write-Host "Created $zip"
}
