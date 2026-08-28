<#
install.ps1
用途: 解压并安装 QtMusic 压缩包内的文件到目标目录
用法:
  在目标机器把 dist\QtMusic.zip 放置到某目录，然后在 PowerShell 中运行:
    .\install.ps1 -ZipPath .\QtMusic.zip -TargetDir "%ProgramFiles%\\QtMusic"
默认 TargetDir: "%ProgramFiles%\\QtMusic"
脚本会解压 zip 到目标目录并可选择创建桌面快捷方式。
#>
param(
    [string]$ZipPath = "./QtMusic.zip",
    [string]$TargetDir = "$env:ProgramFiles\\QtMusic",
    [switch]$CreateShortcut = $true
)

if (!(Test-Path $ZipPath)) {
    Write-Error "找不到 Zip 文件: $ZipPath"
    exit 1
}

if (!(Test-Path $TargetDir)) {
    New-Item -ItemType Directory -Path $TargetDir -Force | Out-Null
}

Write-Host "正在解压 $ZipPath 到 $TargetDir ..."
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $ZipPath), (Resolve-Path $TargetDir))

Write-Host "解压完成。"

if ($CreateShortcut) {
    $exePath = Join-Path $TargetDir "QtMusic.exe"
    if (Test-Path $exePath) {
        $wsh = New-Object -ComObject WScript.Shell
        $desktop = [Environment]::GetFolderPath('Desktop')
        $lnk = $wsh.CreateShortcut((Join-Path $desktop "QtMusic.lnk"))
        $lnk.TargetPath = $exePath
        $lnk.WorkingDirectory = $TargetDir
        $lnk.IconLocation = $exePath
        $lnk.Save()
        Write-Host "已在桌面创建快捷方式: QtMusic.lnk"
    }
    else {
        Write-Warning "未在目标目录找到 QtMusic.exe，跳过快捷方式创建"
    }
}

Write-Host "安装完成。你可以在 $TargetDir 中找到已解压的文件。"
