$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
& (Join-Path $PSScriptRoot 'build.cmd')
if ($LASTEXITCODE -ne 0) {throw 'Test build failed'}
$source='C:\Users\Administrator\Desktop\22'
$run=Join-Path $env:TEMP ('creo-rename-it-'+[guid]::NewGuid().ToString('N'))
New-Item -Type Directory $run | Out-Null
Get-ChildItem "$source\vrt008a-*.prt.*","$source\vrt008a-kj.asm.*" | Copy-Item -Destination $run
New-Item -Type File (Join-Path $run 'isolated-test.marker') | Out-Null
$run | Set-Content "$root\build\latest-test.txt"
$env:PRO_COMM_MSG_EXE='D:\Program Files\PTC\Creo 12.4.0.0\Common Files\x86e_win64\obj\pro_comm_msg.exe'
$env:PATH=(Split-Path $env:PRO_COMM_MSG_EXE)+';D:\Program Files\PTC\Creo 12.4.0.0\Common Files\x86e_win64\lib;'+$env:PATH
Push-Location $run
try { & "$root\build\integration.exe" $root; exit $LASTEXITCODE } finally { Pop-Location }

