param(
    [string]$OutputDir = 'build/pet-repair-20261027/ebsynth-core',
    [string]$VcToolsPath,
    [string]$WindowsSdkPath
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$target = [IO.Path]::GetFullPath((Join-Path $repo $OutputDir))
$revision = '2f5c97c0c21a86bb7334dee61453623e6a3d41c3'
$files = @('include/ebsynth.h','src/ebsynth.cpp','src/ebsynth_cpu.cpp','src/ebsynth_cpu.h',
           'src/ebsynth_cuda.h','src/ebsynth_nocuda.cpp','src/jzq.h','src/stb_image.h',
           'src/stb_image_write.h','README.md')
foreach ($file in $files) {
    $destination = Join-Path $target $file
    [IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
    Invoke-WebRequest -Uri "https://raw.githubusercontent.com/jamriska/ebsynth/$revision/$file" -OutFile $destination -TimeoutSec 30
}
if (!$VcToolsPath) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Specify -VcToolsPath (the MSVC version directory).' }
    $installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$installation) { throw 'No MSVC C++ tools found. Specify -VcToolsPath.' }
    $VcToolsPath = (Get-ChildItem -LiteralPath (Join-Path $installation 'VC/Tools/MSVC') -Directory |
        Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).FullName
}
if (!$WindowsSdkPath) {
    $WindowsSdkPath = (Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots').KitsRoot10
}
$sdkVersion = (Get-ChildItem -LiteralPath (Join-Path $WindowsSdkPath 'Include') -Directory |
    Where-Object { $_.Name -match '^10\.' } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
$previousInclude = $env:INCLUDE
$previousLib = $env:LIB
$previousPath = $env:PATH
try {
    $env:INCLUDE = "$VcToolsPath/include;$WindowsSdkPath/Include/$sdkVersion/ucrt;$WindowsSdkPath/Include/$sdkVersion/shared;$WindowsSdkPath/Include/$sdkVersion/um"
    $env:LIB = "$VcToolsPath/lib/x64;$WindowsSdkPath/Lib/$sdkVersion/ucrt/x64;$WindowsSdkPath/Lib/$sdkVersion/um/x64"
    $env:PATH = "$VcToolsPath/bin/Hostx64/x64;$env:PATH"
    Push-Location -LiteralPath $target
    try {
        & "$VcToolsPath/bin/Hostx64/x64/cl.exe" src/ebsynth.cpp src/ebsynth_cpu.cpp src/ebsynth_nocuda.cpp /DNDEBUG /O2 /openmp /EHsc /nologo /Iinclude /Feebsynth.exe *> compile.log
        if ($LASTEXITCODE -ne 0) { Get-Content compile.log -Tail 30; throw 'EbSynth compilation failed.' }
    } finally { Pop-Location }
} finally {
    $env:INCLUDE = $previousInclude
    $env:LIB = $previousLib
    $env:PATH = $previousPath
}
$sources = foreach ($file in $files) { @{path=$file; sha256=(Get-FileHash -LiteralPath (Join-Path $target $file) -Algorithm SHA256).Hash.ToLower()} }
@{repository='https://github.com/jamriska/ebsynth'; revision=$revision; backend='cpu'; sources=$sources;
    executableSha256=(Get-FileHash -LiteralPath (Join-Path $target 'ebsynth.exe') -Algorithm SHA256).Hash.ToLower()} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $target 'provenance.json') -Encoding utf8
Write-Output (Join-Path $target 'ebsynth.exe')
