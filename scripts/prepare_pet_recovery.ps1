$ErrorActionPreference = 'Stop'
$petRoot = Split-Path -Parent $PSScriptRoot
$petAssets = Join-Path $petRoot 'plugins/desktop_pet/assets/generated/ai-video'
$petScratch = Join-Path $petRoot 'build/pet-quality-20260928/encoded'
New-Item -ItemType Directory -Force $petScratch | Out-Null
# Extract imagegen's six drawn poses. No optical-flow morphing or repainting.
foreach ($name in @('eat', 'sit', 'tumble')) {
    $petSheet = Join-Path $petAssets "recovery/$name-return-sheet.png"
    for ($frame = 0; $frame -lt 6; $frame++) {
        $x = ($frame % 3) * 512
        $y = [math]::Floor($frame / 3) * 512
        $filter = "crop=512:512:${x}:${y},scale=320:320:flags=lanczos"
        # The seated rise's fourth tail extends 3 source pixels into cell five.
        # Include the complete tail and shift its canvas 5 output pixels left;
        # exclude that spill from the next cell. Preserve the actual drawn art.
        if ($name -eq 'sit' -and $frame -eq 3) {
            $filter = 'crop=520:512:0:512,scale=325:320:flags=lanczos,crop=320:320:5:0'
        } elseif ($name -eq 'sit' -and $frame -eq 4) {
            $filter = 'crop=508:512:516:512,pad=512:512:4:0:color=black@0,scale=320:320:flags=lanczos'
        }
        & ffmpeg -hide_banner -loglevel error -y -i $petSheet -vf $filter -frames:v 1 (Join-Path $petScratch "$name-$frame.png")
        if ($LASTEXITCODE) { throw 'Recovery cell export failed' }
    }
    $sequence = @()
    for ($frame = 0; $frame -lt 6; $frame++) {
        $sequence += "file '$name-$frame.png'"
        $sequence += 'duration 0.20'
    }
    $sequence += "file '$name-5.png'"
    $list = Join-Path $petScratch "$name-return.txt"
    Set-Content -LiteralPath $list -Value $sequence -Encoding ascii
    & ffmpeg -hide_banner -loglevel error -y -f concat -safe 0 -i $list -vf format=bgra -fps_mode vfr -c:v libwebp_anim -lossless 1 -loop 1 (Join-Path $petAssets "$name-return.webp")
    if ($LASTEXITCODE) { throw 'Recovery encoding failed' }
}
# Taking out and lifting the bowl is the reverse of putting it away; the original
# chewing footage itself is never reversed.
$sequence = @()
for ($frame = 5; $frame -ge 0; $frame--) {
    $sequence += "file 'eat-$frame.png'"
    $sequence += 'duration 0.16'
}
$sequence += "file 'eat-0.png'"
$list = Join-Path $petScratch 'eat-entry.txt'
Set-Content -LiteralPath $list -Value $sequence -Encoding ascii
& ffmpeg -hide_banner -loglevel error -y -f concat -safe 0 -i $list -vf format=bgra -fps_mode vfr -c:v libwebp_anim -lossless 1 -loop 1 (Join-Path $petAssets 'eat-entry.webp')
if ($LASTEXITCODE) { throw 'Eating entrance encoding failed' }
