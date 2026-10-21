$ErrorActionPreference = 'Stop'
$petRoot = Split-Path -Parent $PSScriptRoot
$petAssets = Join-Path $petRoot 'plugins/desktop_pet/assets/generated/ai-video'
$petScratch = Join-Path $petRoot 'build/pet-refinement/encoded'
New-Item -ItemType Directory -Force $petScratch | Out-Null
$petSheet = Join-Path $petAssets 'peek-side-refined-sheet.png'
# Package the three imagegen cells without repainting; preserve their alpha and aspect ratio.
for ($frame = 0; $frame -lt 3; $frame++) {
    $offset = $frame * 512
    & ffmpeg -hide_banner -loglevel error -y -i $petSheet -vf "crop=512:1024:${offset}:0,scale=160:320:flags=lanczos" -frames:v 1 (Join-Path $petScratch "$frame.png")
    if ($LASTEXITCODE) { throw 'Sprite cell export failed' }
}
$petSequence = @'
file '0.png'
duration 3.4
file '1.png'
duration 0.08
file '2.png'
duration 0.12
file '1.png'
duration 0.08
file '0.png'
duration 2.32
file '0.png'
'@
$petList = Join-Path $petScratch 'blink.txt'
Set-Content -LiteralPath $petList -Value $petSequence -Encoding ascii
foreach ($direction in @('left','right')) {
    $petFilter = if ($direction -eq 'right') { 'hflip,format=bgra' } else { 'format=bgra' }
    & ffmpeg -hide_banner -loglevel error -y -f concat -safe 0 -i $petList -vf $petFilter -fps_mode vfr -c:v libwebp_anim -lossless 1 -loop 0 (Join-Path $petAssets "peek-side-$direction.webp")
    if ($LASTEXITCODE) { throw 'Animated WebP encoding failed' }
}
