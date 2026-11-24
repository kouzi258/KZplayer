param(
    [string]$BuildDir = 'build/deepseek-voice-release-en',
    [string]$ReviewDir = 'build/plugin-ui-review/latest',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$taskRepo = Split-Path $PSScriptRoot -Parent
$taskBuild = [IO.Path]::GetFullPath((Join-Path $taskRepo $BuildDir))
$taskReview = [IO.Path]::GetFullPath((Join-Path $taskRepo $ReviewDir))
$taskTargets = @('QtMusicPluginLayoutAuditTest','QtMusicPageTransitionTest','QtMusicPluginWidgetHostTest',
    'QtMusicLanLibraryLifecycleTest','QtMusicLanPluginUpgradeTest','QtMusicOnlineBridgeTest','QtMusicAdminPluginTest',
    'QtMusicUploadPluginTest','QtMusicMailboxPluginTest','QtMusicTagModerationUiTest',
    'QtMusicMusicAssistantTest','QtMusicDesktopPetTest','QtMusicVisualizerTest',
    'QtMusicThemeSceneTest','QtMusicImmersivePlaybackLayoutTest','QtMusicMvPlayerTest',
    'QtMusicDeepSeekVoiceTest')
if (!$SkipBuild) {
    $taskBuildTargets = @('QtMusic') + $taskTargets
    & (Join-Path $PSScriptRoot 'build_deepseek_voice.ps1') -BuildDir $BuildDir -Targets $taskBuildTargets
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
$taskQtLine = Get-Content -LiteralPath (Join-Path $taskBuild 'CMakeCache.txt') |
    Where-Object { $_ -match '^Qt6_DIR:PATH=' } | Select-Object -First 1
if (!$taskQtLine) { throw 'Qt6_DIR missing; configure the build directory first.' }
$taskQtRoot = ($taskQtLine -replace '^Qt6_DIR:PATH=','') -replace '[/\\]lib[/\\]cmake[/\\]Qt6$',''
$taskOldPath = $env:PATH
$taskOldQpa = $env:QT_QPA_PLATFORM
$taskOldReview = $env:QTMUSIC_PLUGIN_UI_REVIEW_DIR
$taskOldPetReview = $env:QTMUSIC_PET_REVIEW_DIR
$taskOldAssistantReview = $env:QTMUSIC_ASSISTANT_REVIEW_DIR
$taskOldScale = $env:QT_SCALE_FACTOR
$taskResults = [Collections.Generic.List[object]]::new()
[IO.Directory]::CreateDirectory($taskReview) | Out-Null

function Invoke-UiCase([string]$Target, [string]$Name, [string[]]$Cases = @()) {
    $taskExe = Join-Path $taskBuild "$Target.exe"
    if (!(Test-Path -LiteralPath $taskExe)) { $taskExe = Join-Path $taskBuild "assistant_voice/$Target.exe" }
    if (!(Test-Path -LiteralPath $taskExe)) { throw "Missing $Target; rerun without -SkipBuild." }
    $taskText = Join-Path $taskReview "$Name.txt"
    $taskXml = Join-Path $taskReview "$Name.xml"
    $taskArguments = @($Cases) + @('-o',('"' + $taskText + ',txt"'),'-o',('"' + $taskXml + ',junitxml"'))
    $env:QT_QPA_PLATFORM = if ($Target -eq 'QtMusicMvPlayerTest') { 'windows' } else { 'offscreen' }
    $taskProcess = Start-Process -FilePath $taskExe -ArgumentList $taskArguments -WindowStyle Hidden -PassThru -WorkingDirectory $taskBuild
    $taskTimeout = !$taskProcess.WaitForExit(240000)
    if ($taskTimeout) { Stop-Process -Id $taskProcess.Id; $taskProcess.WaitForExit() }
    $taskProcess.Refresh()
    $taskExit = if ($taskTimeout) { -1 } else { $taskProcess.ExitCode }
    $taskBody = if (Test-Path -LiteralPath $taskText) { [IO.File]::ReadAllText($taskText) } else { '' }
    $taskResults.Add([pscustomobject]@{ name=$Name; exitCode=$taskExit; timedOut=$taskTimeout; report=$taskText })
    Write-Output "$Name : exit=$taskExit"
    if ($taskExit -ne 0) { Write-Output $taskBody }
}
try {
    $env:PATH = (Join-Path $taskQtRoot 'bin') + ';' + (Join-Path $taskRepo 'VLC') + ';' + $taskOldPath
    $env:QTMUSIC_PLUGIN_UI_REVIEW_DIR = Join-Path $taskReview 'screenshots'
    $env:QTMUSIC_ASSISTANT_REVIEW_DIR = Join-Path $taskReview 'assistant-terminals'
    $env:QT_SCALE_FACTOR = '1'
    # Keep the long animation-export test opt-in; the normal suite checks its
    # behavior, and a separate short case below renders the chat surfaces.
    $env:QTMUSIC_PET_REVIEW_DIR = $null
    foreach ($taskTarget in $taskTargets) {
        Invoke-UiCase $taskTarget $taskTarget
        if ($taskTarget -eq 'QtMusicPluginLayoutAuditTest') {
            $env:QT_SCALE_FACTOR = '1.5'
            $env:QTMUSIC_PLUGIN_UI_REVIEW_DIR = Join-Path $taskReview 'screenshots-150'
            Invoke-UiCase $taskTarget 'PluginLayoutScale150'
            $env:QT_SCALE_FACTOR = '1'
            $env:QTMUSIC_PLUGIN_UI_REVIEW_DIR = Join-Path $taskReview 'screenshots'
        }
    }
    $env:QTMUSIC_PET_REVIEW_DIR = Join-Path $taskReview 'pet-chat'
    [IO.Directory]::CreateDirectory($env:QTMUSIC_PET_REVIEW_DIR) | Out-Null
    Invoke-UiCase 'QtMusicDesktopPetTest' 'PetChatVisualReview' @('renderChatReviewArtifacts')
    $taskResults | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $taskReview 'results.json') -Encoding utf8
    $taskImages = foreach ($taskFolder in @('screenshots','screenshots-150','assistant-terminals','pet-chat')) {
        $taskImageDir = Join-Path $taskReview $taskFolder
        if (Test-Path -LiteralPath $taskImageDir) {
            Get-ChildItem -LiteralPath $taskImageDir -Filter '*.png'
        }
    }
    $taskCards = foreach ($taskImage in $taskImages | Sort-Object FullName) {
        $taskLabel = [Net.WebUtility]::HtmlEncode($taskImage.Directory.Name + ' / ' + $taskImage.BaseName)
        $taskRelative = $taskImage.Directory.Name + '/' + $taskImage.Name
        "<figure><a href='$taskRelative'><img loading='lazy' src='$taskRelative' alt='$taskLabel'></a><figcaption>$taskLabel</figcaption></figure>"
    }
    $taskHtml = "<!doctype html><meta charset='utf-8'><title>QtMusic plugin UI review</title><style>body{font:14px system-ui;background:#e8edf3;color:#182333;margin:24px}main{display:grid;grid-template-columns:repeat(auto-fit,minmax(440px,1fr));gap:20px}figure{margin:0;background:white;padding:12px;border-radius:8px}img{width:100%;height:auto}figcaption{padding-top:8px;word-break:break-all}</style><h1>QtMusic plugin UI review</h1><main>$($taskCards -join '')</main>"
    [IO.File]::WriteAllText((Join-Path $taskReview 'index.html'),$taskHtml,[Text.UTF8Encoding]::new($false))
    if (@($taskResults | Where-Object { $_.exitCode -ne 0 }).Count -gt 0) { exit 1 }
} finally {
    $env:PATH = $taskOldPath
    $env:QT_QPA_PLATFORM = $taskOldQpa
    $env:QTMUSIC_PLUGIN_UI_REVIEW_DIR = $taskOldReview
    $env:QTMUSIC_PET_REVIEW_DIR = $taskOldPetReview
    $env:QTMUSIC_ASSISTANT_REVIEW_DIR = $taskOldAssistantReview
    $env:QT_SCALE_FACTOR = $taskOldScale
}
