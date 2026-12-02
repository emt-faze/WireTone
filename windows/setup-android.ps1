$ErrorActionPreference = 'Stop'
$destination = Join-Path $env:LOCALAPPDATA 'WireTone'
$archive = Join-Path ([IO.Path]::GetTempPath()) ('wiretone-platform-tools-' + [guid]::NewGuid() + '.zip')
try {
    Invoke-WebRequest 'https://dl.google.com/android/repository/platform-tools-latest-windows.zip' -OutFile $archive
    New-Item -ItemType Directory -Path $destination -Force | Out-Null
    Expand-Archive -LiteralPath $archive -DestinationPath $destination -Force
    & (Join-Path $destination 'platform-tools/adb.exe') version
} finally {
    if (Test-Path -LiteralPath $archive) { Remove-Item -LiteralPath $archive }
}
