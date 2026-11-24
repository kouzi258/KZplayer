param([string]$BuildDir = 'build/deepseek-voice-release-en', [switch]$Clean, [string[]]$Targets = @('QtMusic', 'QtMusicAssistantVoiceTest', 'QtMusicDeepSeekVoiceTest', 'QtMusicAssistantChatTest', 'QtMusicDesktopPetTest'))
$ErrorActionPreference = 'Stop'
$repoPath = Split-Path $PSScriptRoot -Parent
$taskBuild = [IO.Path]::GetFullPath((Join-Path $repoPath $BuildDir))
$taskVc = 'D:\Virtual Stdio\VC\Tools\MSVC\14.44.35207'
$taskSdk = 'D:\Windows Kits\10'
$taskSdkCmake = $taskSdk.Replace('\', '/')
$taskSdkVersion = '10.0.26100.0'
$taskQt = 'D:\worksoft\Qt\6.9.3\msvc2022_64'
$taskTools = 'D:\Virtual Stdio\Common7\IDE\CommonExtensions\Microsoft\CMake'
$taskCmake = 'D:\worksoft\Cmake\bin\cmake.exe'
$env:VSLANG = '1033'
$env:INCLUDE = "$taskVc\include;$taskSdk\Include\$taskSdkVersion\ucrt;$taskSdk\Include\$taskSdkVersion\um;$taskSdk\Include\$taskSdkVersion\shared;$taskSdk\Include\$taskSdkVersion\winrt;$taskSdk\Include\$taskSdkVersion\cppwinrt"
$env:LIB = "$taskVc\lib\x64;$taskSdk\Lib\$taskSdkVersion\ucrt\x64;$taskSdk\Lib\$taskSdkVersion\um\x64"
$env:PATH = "$taskVc\bin\Hostx64\x64;$taskSdk\bin\$taskSdkVersion\x64;$taskTools\bin;$taskTools\Ninja;$taskQt\bin;$env:PATH"
[IO.Directory]::CreateDirectory($taskBuild) | Out-Null
& $taskCmake -S $repoPath -B $taskBuild -G Ninja '-DCMAKE_BUILD_TYPE=Release' "-DCMAKE_PREFIX_PATH=$taskQt" '-DBUILD_TESTING=ON' "-DCMAKE_MT=$taskSdkCmake/bin/$taskSdkVersion/x64/mt.exe" "-DCMAKE_RC_COMPILER=$taskSdkCmake/bin/$taskSdkVersion/x64/rc.exe" *> (Join-Path $taskBuild 'voice-configure.log')
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath (Join-Path $taskBuild 'voice-configure.log') -Tail 35; exit $LASTEXITCODE }
& 'E:\Qwen3-TTS-Local\.venv\Scripts\python.exe' (Join-Path $repoPath 'scripts/fix_msvc_deps.py') $taskBuild
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Clean) {
    & "$taskTools\Ninja\ninja.exe" -C $taskBuild -t clean *> (Join-Path $taskBuild 'voice-clean.log')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& $taskCmake --build $taskBuild --parallel 4 --target @Targets *> (Join-Path $taskBuild 'voice-build.log')
$taskExit = $LASTEXITCODE
Get-Content -LiteralPath (Join-Path $taskBuild 'voice-build.log') -Tail 25
exit $taskExit
