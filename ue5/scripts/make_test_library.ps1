# A small tagged music library for the UE app's song picker (FLAC and WAV, two artists, three albums, Korean
# tags, track numbers, one embedded cover), cut from the local test tracks with ffmpeg.
#   .\ue5\scripts\make_test_library.ps1 [-Out .ue5-local\test-library]
param([string] $Out = '.ue5-local\test-library')
$ErrorActionPreference = 'Stop'
$src = '.ue5-local\test-audio\pop-structure-44k.wav'
$cover = '.ue5-local\export\screens\cover-blueRoom.png'
$tracks = @(
  @{ dir = 'Blue Room\Sessions';         file = '01 Opening.flac';   artist = 'Blue Room';   album = 'Sessions';        n = 1; title = 'Opening';            start = 0;  cover = $true },
  @{ dir = 'Blue Room\Sessions';         file = '02 Night Drive.flac'; artist = 'Blue Room'; album = 'Sessions';        n = 2; title = 'Night Drive';        start = 30; cover = $true },
  @{ dir = 'Blue Room\Live at the Dome'; file = '01 Opening (Live).flac'; artist = 'Blue Room'; album = 'Live at the Dome'; n = 1; title = 'Opening (Live)'; start = 45; cover = $false },
  @{ dir = '송투콘서트 밴드\밤하늘';         file = '01 밤하늘의 퍼레이드.flac'; artist = '송투콘서트 밴드'; album = '밤하늘'; n = 1; title = '밤하늘의 퍼레이드'; start = 60; cover = $false },
  @{ dir = '송투콘서트 밴드\밤하늘';         file = '02 도쿄 돔.flac';       artist = '송투콘서트 밴드'; album = '밤하늘'; n = 2; title = '도쿄 돔';         start = 90; cover = $false },
  @{ dir = 'Loose';                      file = 'untagged demo.wav'; artist = $null; album = $null; n = 0; title = $null; start = 100; cover = $false }
)
foreach ($t in $tracks) {
  $d = Join-Path $Out $t.dir
  New-Item -ItemType Directory -Force $d | Out-Null
  $f = Join-Path $d $t.file
  $args = @('-y', '-loglevel', 'error', '-ss', $t.start, '-t', '25', '-i', $src)
  if ($t.cover) { $args += @('-i', $cover, '-map', '0:a', '-map', '1:v', '-c:v', 'png', '-disposition:v', 'attached_pic') }
  if ($t.artist) { $args += @('-metadata', "artist=$($t.artist)", '-metadata', "album_artist=$($t.artist)", '-metadata', "album=$($t.album)", '-metadata', "title=$($t.title)", '-metadata', "track=$($t.n)") }
  if ($f.EndsWith('.flac')) { $args += @('-c:a', 'flac') }
  $args += $f
  & ffmpeg @args
  "{0}  {1:N0} KB" -f $f, ((Get-Item $f).Length / 1KB)
}
