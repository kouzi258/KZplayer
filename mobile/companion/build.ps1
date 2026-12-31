param(
    [string]$Jdk = $env:JAVA_HOME,
    [string]$Sdk = $env:ANDROID_HOME,
    [string]$BuildTools = '',
    [string]$Platform = '',
    [ValidateSet('Test','Release')][string]$Channel = 'Test',
    [string]$KeyStore,
    [string]$KeyAlias
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
if (!$Sdk) { $Sdk="$root/build/android-kit" }
if (!$Jdk) { throw 'Specify a JDK 17 or 21 with -Jdk.' }
if (!$BuildTools) { $BuildTools = if(Test-Path "$Sdk/android-15/aapt2.exe") {"$Sdk/android-15"} else {"$Sdk/build-tools/35.0.0"} }
if (!$Platform) { $Platform=if(Test-Path "$Sdk/android-35/android.jar") {"$Sdk/android-35"} else {"$Sdk/platforms/android-35"} }
$dest="$root/build/android-link"
$release=$Channel -eq 'Release'
$output="$root/output/$($Channel.ToLowerInvariant())/android"
$name=if ($release) { 'QtMusic-Link.apk' } else { 'QtMusic-Link-test.apk' }
$debugKey="$dest/local-debug.p12"
if ($release) {
    if (!$KeyStore -or !$KeyAlias) { throw 'Release requires -KeyStore and -KeyAlias. Debug signing is disabled.' }
    $key=(Resolve-Path -LiteralPath $KeyStore).Path
    if ((Split-Path -Leaf $key) -eq 'local-debug.p12' -or
        ((Test-Path -LiteralPath $debugKey) -and
         (Get-FileHash -LiteralPath $debugKey).Hash -eq (Get-FileHash -LiteralPath $key).Hash)) {
        throw 'A debug key cannot sign a Release build.'
    }
} elseif ($KeyStore -or $KeyAlias) { throw 'Select -Channel Release to use a release keystore.' }
. "$PSScriptRoot/build-workspace.ps1"
Invoke-LinkBuildWorkspace -Parent $dest -Kind work -Action {
    param($work)
    New-Item -ItemType Directory -Force -Path "$work/classes","$work/dex","$work/assets" | Out-Null
    function Invoke-AndroidBuildTool([string]$Tool, [string[]]$Arguments) {
        & $Tool @Arguments
        if($LASTEXITCODE) { throw "Build failed in $Tool ($LASTEXITCODE)" }
    }
    $android="$Platform/android.jar"
    Copy-Item "$PSScriptRoot/assets/*" "$work/assets"
    Copy-Item "$root/styles/scenes/lake-*.png" "$work/assets"
    Invoke-AndroidBuildTool "$BuildTools/aapt2.exe" @('compile','--dir',"$PSScriptRoot/res",'-o',"$work/resources.zip")
    Invoke-AndroidBuildTool "$BuildTools/aapt2.exe" @('link','-o',"$work/base.apk",'-I',$android,'--manifest',"$PSScriptRoot/AndroidManifest.xml",'-A',"$work/assets","$work/resources.zip")
    $files=@(Get-ChildItem "$PSScriptRoot/src" -Recurse -Filter '*.java' | Select-Object -ExpandProperty FullName)
    $files += "$root/mobile/android/package/src/com/qtmusic/mobile/CredentialCipher.java"
    Invoke-AndroidBuildTool "$Jdk/bin/javac.exe" (@('-encoding','UTF-8','-source','8','-target','8','-bootclasspath',"$android;$BuildTools/core-lambda-stubs.jar",'-d',"$work/classes")+$files)
    Invoke-AndroidBuildTool "$Jdk/bin/jar.exe" @('cf',"$work/classes.jar",'-C',"$work/classes",'.')
    Invoke-AndroidBuildTool "$Jdk/bin/java.exe" @('-cp',"$BuildTools/lib/d8.jar",'com.android.tools.r8.D8','--min-api','28','--lib',$android,'--output',"$work/dex","$work/classes.jar")
    Invoke-AndroidBuildTool "$Jdk/bin/jar.exe" @('uf',"$work/base.apk",'-C',"$work/dex",'classes.dex')
    Invoke-AndroidBuildTool "$BuildTools/zipalign.exe" @('-p','4',"$work/base.apk","$work/aligned.apk")
    if (!$release -and !(Test-Path -LiteralPath $debugKey)) {
        Invoke-AndroidBuildTool "$Jdk/bin/keytool.exe" @('-genkeypair','-keystore',$debugKey,'-storepass','android','-keypass','android','-alias','preview','-dname','CN=QtMusic Local Debug','-keyalg','RSA','-keysize','2048','-validity','5000')
    }
    $apk="$work/$name"
    $sign=@('-jar',"$BuildTools/lib/apksigner.jar",'sign','--v4-signing-enabled','false')
    if ($release) {
        # apksigner prompts interactively. Never put release passwords in arguments or the workspace.
        $sign+=@('--ks',$key,'--ks-key-alias',$KeyAlias)
    } else {
        $sign+=@('--ks',$debugKey,'--ks-pass','pass:android')
    }
    Invoke-AndroidBuildTool "$Jdk/bin/java.exe" ($sign+@('--out',$apk,"$work/aligned.apk"))
    Invoke-AndroidBuildTool "$Jdk/bin/java.exe" @('-jar',"$BuildTools/lib/apksigner.jar",'verify','--verbose',$apk)
    [void][IO.Directory]::CreateDirectory($output)
    $hash=(Get-FileHash -LiteralPath $apk -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($release -and ((Test-Path -LiteralPath "$output/$name") -or (Test-Path -LiteralPath "$output/$name.sha256"))) {
        throw 'Archive the previous Release APK and checksum before packaging another one.'
    }
    Copy-Item -LiteralPath $apk -Destination "$output/$name" -Force
    [IO.File]::WriteAllText("$output/$name.sha256","$hash  $name"+[char]10,[Text.Encoding]::ASCII)
    Get-Item -LiteralPath "$output/$name" | Select-Object FullName,Length
}
