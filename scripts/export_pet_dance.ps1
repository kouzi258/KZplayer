#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Sheet,
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [ValidateRange(2, 8)][int]$FramesPerSecond = 4
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.Drawing

# ImageGen draws the poses. This exporter only extracts the 4x3 cells,
# decodes the chroma matte, and encodes shared-palette animation files.
$sourcePath = (Resolve-Path -LiteralPath $Sheet).Path
$targetPath = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $targetPath) {
    throw "Output already exists; choose a new directory: $targetPath"
}
$probe = & ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of json $sourcePath
if ($LASTEXITCODE -ne 0) { throw 'Cannot read source sheet' }
$dimensions = ($probe | ConvertFrom-Json).streams[0]
$cellWidth = [int][Math]::Floor($dimensions.width / 4)
$cellHeight = [int][Math]::Floor($dimensions.height / 3)
[IO.Directory]::CreateDirectory($targetPath) | Out-Null
$framesPath = Join-Path $targetPath 'frames'
[IO.Directory]::CreateDirectory($framesPath) | Out-Null

$bounds = @()
for ($index = 0; $index -lt 12; $index++) {
    $left = ($index % 4) * $cellWidth
    $top = [int][Math]::Floor($index / 4) * $cellHeight
    $filter = "crop=${cellWidth}:${cellHeight}:${left}:${top},format=rgba,colorkey=0x00FF00:0.18:0.06,despill=type=green"
    $framePath = Join-Path $framesPath ('raw_{0:D2}.png' -f $index)
    & ffmpeg -v error -i $sourcePath -vf $filter -frames:v 1 -update 1 $framePath
    if ($LASTEXITCODE -ne 0) { throw "Cannot extract frame $index" }
    $bitmap = [Drawing.Bitmap]::FromFile($framePath)
    try {
        $minX = $cellWidth; $minY = $cellHeight; $maxX = -1; $maxY = -1
        for ($y = 0; $y -lt $cellHeight; $y++) {
            for ($x = 0; $x -lt $cellWidth; $x++) {
                if ($bitmap.GetPixel($x, $y).A -le 32) { continue }
                $minX = [Math]::Min($minX, $x); $maxX = [Math]::Max($maxX, $x)
                $minY = [Math]::Min($minY, $y); $maxY = [Math]::Max($maxY, $y)
            }
        }
        if ($maxX -lt 0) { throw "Empty frame $index" }
        if ($minX -eq 0 -or $minY -eq 0 -or $maxX -eq ($cellWidth - 1) -or $maxY -eq ($cellHeight - 1)) {
            throw "Character touches cell boundary in frame $index; regenerate with more margin"
        }
        $bounds += [pscustomobject]@{ X=$minX; Y=$minY; W=($maxX-$minX+1); H=($maxY-$minY+1) }
    } finally { $bitmap.Dispose() }
}

# Use one scale for the whole sequence and a shared foot baseline, avoiding
# layout jitter between source-sheet rows without changing the drawn poses.
$maxExtent = ($bounds | ForEach-Object { [Math]::Max($_.W, $_.H) } | Measure-Object -Maximum).Maximum
$scale = 288.0 / $maxExtent
for ($index = 0; $index -lt 12; $index++) {
    $box = $bounds[$index]
    $width = [int][Math]::Round($box.W * $scale)
    $height = [int][Math]::Round($box.H * $scale)
    $rawPath = Join-Path $framesPath ('raw_{0:D2}.png' -f $index)
    $filter = "crop=$($box.W):$($box.H):$($box.X):$($box.Y),scale=${width}:${height}:flags=lanczos,pad=320:320:(ow-iw)/2:304-ih:color=0x00000000"
    & ffmpeg -v error -i $rawPath -vf $filter -frames:v 1 -update 1 (Join-Path $framesPath ('frame_{0:D2}.png' -f $index))
    if ($LASTEXITCODE -ne 0) { throw "Cannot align frame $index" }
    Remove-Item -LiteralPath $rawPath
}

$sequencePath = Join-Path $framesPath 'frame_%02d.png'
$gifPath = Join-Path $targetPath 'dance.gif'
& ffmpeg -v error -framerate $FramesPerSecond -i $sequencePath -filter_complex '[0:v]split[a][b];[a]palettegen=reserve_transparent=1:stats_mode=full[p];[b][p]paletteuse=dither=sierra2_4a:alpha_threshold=128' -loop 0 $gifPath
if ($LASTEXITCODE -ne 0) { throw 'Cannot encode GIF' }

# Full-alpha APNG is useful outside the GIF-only import UI.
& ffmpeg -v error -framerate $FramesPerSecond -i $sequencePath -plays 0 -f apng (Join-Path $targetPath 'dance.apng')
if ($LASTEXITCODE -ne 0) { throw 'Cannot encode APNG' }
& ffmpeg -v error -framerate 1 -i $sequencePath -vf 'tile=4x3' -frames:v 1 -update 1 (Join-Path $targetPath 'spritesheet.png')
if ($LASTEXITCODE -ne 0) { throw 'Cannot assemble transparent sprite sheet' }

[ordered]@{
    frames = 12
    width = 320
    height = 320
    fps = $FramesPerSecond
    loopDurationMs = 12000 / $FramesPerSecond
    background = 'transparent'
    order = 'row-major, 4 columns x 3 rows'
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $targetPath 'animation.json') -Encoding UTF8
Write-Output $gifPath
