param(
    [string]$QtBinDir = '',
    [string]$CMake = 'cmake',
    [string]$ReportDir = 'build/android-static-review',
    [switch]$CheckLegacyBaseline
)
$ErrorActionPreference = 'Stop'
$taskRoot = Split-Path $PSScriptRoot -Parent
$taskReport = [IO.Path]::GetFullPath((Join-Path $taskRoot $ReportDir))
$taskResults = [Collections.Generic.List[object]]::new()

function Assert-Static([string]$Name, [bool]$Condition) {
    $taskResults.Add([pscustomobject]@{check=$Name; status=$(if ($Condition) {'passed'} else {'failed'})})
    if (!$Condition) { throw "Static check failed: $Name" }
}

try {
    $taskCore = [IO.File]::ReadAllText((Join-Path $taskRoot 'cmake/QtMusicCore.cmake'))
    Assert-Static 'Shared core has no Widgets or VLC link dependency' ($taskCore -notmatch 'Qt::Widgets|VLCQt|LIBVLC_LIBRARY')
    $taskTargets = [regex]::Matches($taskCore, 'add_library\((QtMusic\w+)\s+STATIC') | ForEach-Object { $_.Groups[1].Value }
    Assert-Static '13 shared libraries are defined once' (($taskTargets.Count -eq 13) -and (($taskTargets | Sort-Object -Unique).Count -eq 13))
    foreach ($taskMatch in [regex]::Matches($taskCore, '[a-zA-Z0-9_./-]+\.(?:cpp|h|qrc)\b')) {
        $taskRelative = $taskMatch.Value
        if ($taskRelative.StartsWith('tests/')) { continue }
        Assert-Static "Core source exists: $taskRelative" (Test-Path -LiteralPath (Join-Path $taskRoot $taskRelative) -PathType Leaf)
    }

    [xml]$taskManifest = [IO.File]::ReadAllText((Join-Path $taskRoot 'mobile/android/package/AndroidManifest.xml'))
    $taskApplication = $taskManifest.manifest.application
    $taskAndroidNamespace = 'http://schemas.android.com/apk/res/android'
    Assert-Static 'Android backup is disabled for device-bound credentials' ($taskApplication.GetAttribute('allowBackup',$taskAndroidNamespace) -eq 'false')
    Assert-Static 'Manifest does not enable cleartext traffic' ($taskApplication.GetAttribute('usesCleartextTraffic',$taskAndroidNamespace) -eq 'false')
    $taskPermissions = @($taskManifest.manifest.'uses-permission' | ForEach-Object { $_.GetAttribute('name',$taskAndroidNamespace) })
    $taskAllowedPermissions = @('android.permission.INTERNET','android.permission.ACCESS_NETWORK_STATE',
        'android.permission.FOREGROUND_SERVICE','android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK','android.permission.WAKE_LOCK')
    Assert-Static 'Only network and foreground playback permissions are requested' (@($taskPermissions | Where-Object { $_ -notin $taskAllowedPermissions }).Count -eq 0)
    foreach ($taskPermission in $taskAllowedPermissions) {
        Assert-Static "Required permission: $taskPermission" ($taskPermissions -contains $taskPermission)
    }
    $taskService = $taskApplication.service
    Assert-Static 'Playback service is private and declares its foreground type' ($taskService.GetAttribute('name',$taskAndroidNamespace) -eq 'com.qtmusic.mobile.PlaybackService' -and
        $taskService.GetAttribute('exported',$taskAndroidNamespace) -eq 'false' -and $taskService.GetAttribute('foregroundServiceType',$taskAndroidNamespace) -eq 'mediaPlayback')
    $taskPlaybackJavaRoot = Join-Path $taskRoot 'mobile/android/package/src/com/qtmusic/mobile'
    foreach ($taskClass in @('PlaybackService','PlaybackNetwork','PlaybackStore','PlaybackBridge')) {
        Assert-Static "Native playback class exists: $taskClass" (Test-Path -LiteralPath (Join-Path $taskPlaybackJavaRoot "$taskClass.java"))
    }
    $taskPlaybackBridge = [IO.File]::ReadAllText((Join-Path $taskPlaybackJavaRoot 'PlaybackBridge.java'))
    foreach ($taskMethod in @('attach','command','snapshot','detach','background')) {
        Assert-Static "Playback JNI entry point: $taskMethod" ($taskPlaybackBridge -match "public static (String|void) $taskMethod\(")
    }
    $taskGradle = [IO.File]::ReadAllText((Join-Path $taskRoot 'mobile/android/package/build.gradle'))
    $taskVersions = @([regex]::Matches($taskGradle, 'androidx\.media3:[^:]+:([0-9.]+)') | ForEach-Object { $_.Groups[1].Value })
    Assert-Static 'Media3 dependencies use one pinned version' ($taskVersions.Count -eq 3 -and ($taskVersions | Sort-Object -Unique).Count -eq 1)

    $taskBridge = [IO.File]::ReadAllText((Join-Path $taskRoot 'platform/android/androidcredentialcipher.cpp'))
    $taskJava = [IO.File]::ReadAllText((Join-Path $taskRoot 'mobile/android/package/src/com/qtmusic/mobile/CredentialCipher.java'))
    Assert-Static 'JNI class and Java package agree' ($taskBridge.Contains('com/qtmusic/mobile/CredentialCipher') -and $taskJava.Contains('package com.qtmusic.mobile;'))
    foreach ($taskMethod in @('seal','open','available')) {
        Assert-Static "JNI entry point exists: $taskMethod" ($taskJava -match "public static (String|boolean) $taskMethod\(")
    }
    $taskMobileCmake = [IO.File]::ReadAllText((Join-Path $taskRoot 'mobile/android/CMakeLists.txt'))
    foreach ($taskSource in Get-ChildItem -LiteralPath (Join-Path $taskRoot 'mobile/android') -File | Where-Object { $_.Extension -in @('.cpp','.h') }) {
        Assert-Static "Mobile source is registered: $($taskSource.Name)" ($taskMobileCmake.Contains($taskSource.Name))
    }
    $taskMobileSources = (Get-ChildItem -LiteralPath (Join-Path $taskRoot 'mobile/android') -File |
        Where-Object { $_.Extension -in @('.cpp','.h') } | ForEach-Object { [IO.File]::ReadAllText($_.FullName) }) -join "`n"
    Assert-Static 'Mobile composition uses shared storage without direct SQL or QWidget dependencies' ($taskMobileSources -notmatch '#include\s*[<"](?:QSql|QWidget|QMainWindow|QApplication)')
    Assert-Static 'Mobile target is independent of desktop UI and playback libraries' ($taskMobileCmake -notmatch 'Qt::Widgets|VLCQt|LIBVLC_LIBRARY')
    foreach ($taskFile in Get-ChildItem -LiteralPath (Join-Path $taskRoot 'mobile/android/qml') -Filter '*.qml') {
        Assert-Static "QML resource is registered: $($taskFile.Name)" ($taskMobileCmake.Contains('qml/'+$taskFile.Name))
        if ($QtBinDir) {
            & (Join-Path $QtBinDir 'qmllint.exe') -I (Join-Path $QtBinDir '../qml') $taskFile.FullName
            Assert-Static "qmllint: $($taskFile.Name)" ($LASTEXITCODE -eq 0)
        }
    }
    if (!$QtBinDir) { $taskResults.Add([pscustomobject]@{check='qmllint'; status='not run: QtBinDir not provided'}) }
    if ($CheckLegacyBaseline) {
        & $CMake "-DQTMUSIC_SOURCE_DIR=$taskRoot" -P (Join-Path $PSScriptRoot 'check_execution_baseline.cmake')
        Assert-Static 'Existing architecture baseline' ($LASTEXITCODE -eq 0)
    } else {
        # The full historical suite also requires desktop/server test assets.
        $taskResults.Add([pscustomobject]@{check='Existing architecture baseline'; status='not run: optional -CheckLegacyBaseline'})
    }
} finally {
    [IO.Directory]::CreateDirectory($taskReport) | Out-Null
    $taskResults | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $taskReport 'results.json') -Encoding utf8
    $taskResults | Where-Object { $_.check -notlike 'Core source exists:*' } | Format-Table -AutoSize
    Write-Output 'Static source checks only. Android C++, Java, packaging and device behavior have NOT been compiled or validated.'
}
