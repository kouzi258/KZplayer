param(
    [string]$Python = 'python',
    [string]$WorkDir = 'build/pet-repair-20261027/nod',
    [string]$Ebsynth = 'build/pet-repair-20261027/ebsynth-core/ebsynth.exe',
    [switch]$Fresh
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location -LiteralPath $repo
try {
    if (!(Test-Path -LiteralPath $Ebsynth)) {
        & (Join-Path $PSScriptRoot 'setup-ebsynth.ps1') -OutputDir (Split-Path $Ebsynth -Parent)
    }
    $script = Join-Path $PSScriptRoot 'workflow.py'
    function Invoke-Stage([string[]]$StageArguments) {
        & $Python $script @StageArguments --work $WorkDir
        if ($LASTEXITCODE -ne 0) { throw "Workflow stage failed: $($StageArguments[0])" }
    }
    Invoke-Stage @('prepare','--source','plugins/desktop_pet/assets/generated/ai-video/nod.webp')
    foreach ($frame in @(0,40,120)) {
        $name = '{0:D4}' -f $frame
        Invoke-Stage @('import-key','--frame',"$frame",'--image',"plugins/desktop_pet/assets/generated/repair-v1/keyframes/nod-$name-master.png")
    }
    $propagation = @('propagate','--ebsynth',$Ebsynth)
    if ($Fresh) { $propagation += '--fresh' }
    Invoke-Stage $propagation
    Invoke-Stage @('pack')
    Invoke-Stage @('review')
    Invoke-Stage @('stabilize')
    Invoke-Stage @('pack','--sequence','stable-frames')
    Invoke-Stage @('review','--sequence','stable-frames')
    Invoke-Stage @('export-preview','--destination','plugins/desktop_pet/assets/generated/repair-v1/preview')
    Write-Output ([IO.Path]::GetFullPath((Join-Path $repo "$WorkDir/review-stable.html")))
} finally { Pop-Location }
