<#
package.ps1
用法: 在仓库根目录运行 PowerShell:
  .\packaging\package.ps1
可选参数:
  -OutputZip <path>    输出 zip 路径 (默认: dist\QtMusic.zip)
  -Sources <array>     要包含的相对路径数组

脚本将把指定文件/文件夹复制到临时目录并打包为 zip，zip 中包含一个简单的安装脚本 install.ps1
#>
param(
    [string]$OutputZip = "dist\QtMusic.zip",
    [string[]]$Sources = @(
        "build\\Debug\\QtMusic.exe",
        "VLC",
        "musics",
        "images",
        "resource.qrc",
        "README.md"
    )
)

$cwd = Split-Path -Path $MyInvocation.MyCommand.Path -Parent
Push-Location $cwd\..\

Write-Host "打包开始..."
$distDir = Join-Path -Path (Get-Location) -ChildPath "dist"
$tempDir = Join-Path -Path $env:TEMP -ChildPath "QtMusic_pkg_temp"
if (Test-Path $tempDir) { Remove-Item -Recurse -Force $tempDir }
New-Item -ItemType Directory -Path $tempDir | Out-Null

foreach ($s in $Sources) {
    $full = Join-Path -Path (Get-Location) -ChildPath $s
    if (Test-Path $full) {
        Write-Host "包含: $s"
        $dest = Join-Path $tempDir (Split-Path $s -Leaf)
        Copy-Item -Path $full -Destination $dest -Recurse -Force
    }
    else {
        Write-Warning "未找到源: $s （将跳过）"
    }
}

# 复制安装脚本
$installScriptSrc = Join-Path -Path (Get-Location) -ChildPath "packaging\\install.ps1"
if (Test-Path $installScriptSrc) {
    Copy-Item -Path $installScriptSrc -Destination $tempDir -Force
}

if (!(Test-Path $distDir)) { New-Item -ItemType Directory -Path $distDir | Out-Null }
if (Test-Path $OutputZip) { Remove-Item -Force $OutputZip }

Write-Host "正在创建 zip: $OutputZip ..."
Compress-Archive -Path (Join-Path $tempDir '*') -DestinationPath $OutputZip -Force

# 清理临时目录
Remove-Item -Recurse -Force $tempDir

Write-Host "打包完成: $OutputZip"
Pop-Location
