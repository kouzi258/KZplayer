param(
    [string]$Jdk=$env:JAVA_HOME,
    [string]$Sdk=$env:ANDROID_HOME,
    [string]$Serial='emulator-5584',
    [ValidateSet('all','play','files','resume','queue')][string]$Mode='all',
    [switch]$Reuse,
    [switch]$RealDesktop
)
# Runs a separate test package. The companion APK and its data stay untouched.
$ErrorActionPreference='Stop'
if ($Serial -notmatch '^emulator-\d+$') {throw 'Use a local Android emulator'}
$dir=(Resolve-Path "$PSScriptRoot/..").Path
$root=(Resolve-Path "$dir/../..").Path
$dest="$root/build/android-link"
$key="$dest/local-debug.p12"
$bt=if(Test-Path "$Sdk/android-15/aapt2.exe"){"$Sdk/android-15"}else{"$Sdk/build-tools/35.0.0"}
$android=if(Test-Path "$Sdk/android-35/android.jar"){"$Sdk/android-35/android.jar"}else{"$Sdk/platforms/android-35/android.jar"}
function Invoke-TestTool([string]$File,[string[]]$Arguments) {
    & $File @Arguments
    if($LASTEXITCODE){throw "Test failed $File ($LASTEXITCODE)"}
}
$adb="$Sdk/platform-tools/adb.exe"
if(!$Reuse) {
    . "$dir/build-workspace.ps1"
    Invoke-LinkBuildWorkspace -Parent $dest -Kind probe -Action {
        param($work)
        New-Item -ItemType Directory -Path "$work/classes","$work/dex" -Force|Out-Null
        $manifest=@"
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="com.qtmusic.link.probe">
        <uses-sdk android:minSdkVersion="29" android:targetSdkVersion="35"/>
        <uses-permission android:name="android.permission.INTERNET"/>
        <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>
        <uses-permission android:name="android.permission.FOREGROUND_SERVICE_DATA_SYNC"/>
        <uses-permission android:name="android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK"/>
        <uses-permission android:name="android.permission.WAKE_LOCK"/>
        <application android:allowBackup="false">
            <service android:name="com.qtmusic.link.DeckService" android:exported="false" android:foregroundServiceType="mediaPlayback"/>
            <activity android:name="com.qtmusic.link.Probe" android:exported="true" />
            <service android:name="com.qtmusic.link.ExchangeService" android:exported="false" android:foregroundServiceType="dataSync"/>
        </application>
</manifest>
"@
        [IO.File]::WriteAllText("$work/AndroidManifest.xml",$manifest)
        Invoke-TestTool "$bt/aapt2.exe" @('link','-o',"$work/probe.apk",'-I',$android,'--manifest',"$work/AndroidManifest.xml")
        $src=@(Get-ChildItem "$dir/src" -Filter *.java -Recurse|Select-Object -ExpandProperty FullName)
        $src+="$dir/../android/package/src/com/qtmusic/mobile/CredentialCipher.java"
        $src+="$PSScriptRoot/Probe.java"
        Invoke-TestTool "$Jdk/bin/javac.exe" (@('-Xlint:-options','-encoding','UTF-8','-source','8','-target','8','-bootclasspath',"$android;$bt/core-lambda-stubs.jar",'-d',"$work/classes")+$src)
        Invoke-TestTool "$Jdk/bin/jar.exe" @('cf',"$work/classes.jar",'-C',"$work/classes",'.')
        Invoke-TestTool "$Jdk/bin/java.exe" @('-cp',"$bt/lib/d8.jar",'com.android.tools.r8.D8','--min-api','29','--lib',$android,'--output',"$work/dex","$work/classes.jar")
        Invoke-TestTool "$Jdk/bin/jar.exe" @('uf',"$work/probe.apk",'-C',"$work/dex",'classes.dex')
        Invoke-TestTool "$bt/zipalign.exe" @('-p','4',"$work/probe.apk","$work/align.apk")
        Invoke-TestTool "$Jdk/bin/java.exe" @('-jar',"$bt/lib/apksigner.jar",'sign','--v4-signing-enabled','false','--ks',$key,'--ks-pass','pass:android','--out',"$work/check.apk","$work/align.apk")
        Invoke-TestTool $adb @('-s',$Serial,'install','-r',"$work/check.apk")
    }
}
# Fixture metrics are reset at each sample. Keep timing separate from the
# deterministic protocol budget so slower CI emulators can run this too.
function Read-LinkSample {
    (Invoke-RestMethod 'https://127.0.0.1:49231/probe' -SkipCertificateCheck -NoProxy).payload
}
$null=Read-LinkSample
$when=(& $adb -s $Serial shell 'date +%s.%3N').Trim()
$speed = $RealDesktop.IsPresent -and $env:QTMUSIC_TEST_PHONE_SPEED -eq '1'
Invoke-TestTool $adb @('-s',$Serial,'shell','am','start','-W','-S','-n','com.qtmusic.link.probe/com.qtmusic.link.Probe','--es','test',$Mode,'--ez','qt',$RealDesktop.IsPresent.ToString().ToLowerInvariant(),'--ez','speed',$speed.ToString().ToLowerInvariant())
$max=(Get-Date).AddSeconds(120)
do {
    Start-Sleep -Milliseconds 550
    $messages=(& $adb -s $Serial logcat -d -v raw -T $when -s QtLinkProbe:I) -join [Environment]::NewLine
}while ($messages -notmatch 'PASS|FAIL|ERROR' -and (Get-Date) -lt $max)
$messages
if($messages -notmatch 'PASS'){throw 'Link performance regression'}
$metrics=Read-LinkSample
$metrics | ConvertTo-Json -Compress
if($metrics.errors -ne 0){throw 'The receiver rejected transferred bytes'}
if($Mode -in @('files','all')){
    # 9,485,228 bytes. Old clients use 384 KiB / 1 MiB per part.
    $desktopParts=if($metrics.legacy){25}else{7}
    $httpParts=if($metrics.legacy){10}else{4}
    if($metrics.httpDownload -ne 1 -or $metrics.httpWrite -ne $httpParts){throw 'Unexpected HTTP request count'}
    if(!$RealDesktop){
        if($metrics.pcWrite -ne $desktopParts -or ($Mode -eq 'files' -and $metrics.pcRead -ne $desktopParts)){
            throw 'Unexpected desktop request count'
        }
        if(!$metrics.legacy -and $metrics.pcConnections -gt 3){throw 'Desktop connection reuse regression'}
    }
}
if ($Mode -eq 'all') {
    # Restart only the isolated probe process, keeping its SQLite database and task journal.
    $when=(& $adb -s $Serial shell 'date +%s.%3N').Trim()
    Invoke-TestTool $adb @('-s',$Serial,'shell','am','start','-W','-S','-n','com.qtmusic.link.probe/com.qtmusic.link.Probe','--es','test','replay')
    $max=(Get-Date).AddSeconds(30)
    do {
        Start-Sleep -Milliseconds 350
        $messages=(& $adb -s $Serial logcat -d -v raw -T $when -s QtLinkProbe:I) -join [Environment]::NewLine
    } while ($messages -notmatch 'RESTORE_OK|RESTORE_FAIL|ERROR' -and (Get-Date) -lt $max)
    $messages
    if ($messages -notmatch 'RESTORE_OK') {throw 'Local catalog recovery regression'}
}
