# Each build owns exactly one empty directory. Keep the signing key and
# the final APK outside it. The probe already lives on the emulator.
function Invoke-LinkBuildWorkspace {
    param(
        [Parameter(Mandatory)][string]$Parent,
        [Parameter(Mandatory)][ValidateSet('work','probe')][string]$Kind,
        [Parameter(Mandatory)][scriptblock]$Action
    )
    $base = [IO.Directory]::CreateDirectory($Parent).FullName
    if ([IO.DirectoryInfo]::new($base).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Cannot create a temporary build under a linked directory."
    }
    $leaf = $Kind + '-' + [guid]::NewGuid().ToString('N')
    $expected = Join-Path $base $leaf
    $created = New-Item -ItemType Directory -Path $expected -ErrorAction Stop
    try {
        & $Action $created.FullName
    } finally {
        if (Test-Path -LiteralPath $expected) {
            $item = Get-Item -LiteralPath $expected -Force
            $resolved = (Resolve-Path -LiteralPath $expected).ProviderPath
            if ($resolved -ne $created.FullName -or $item.Parent.FullName -ne $base -or
                $item.Name -ne $leaf -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Temporary directory changed during the build. Kept $expected"
            }
            Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction Stop
        }
    }
}
