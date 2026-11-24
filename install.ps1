param([switch]$Uninstall)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$config=Join-Path ([Environment]::GetFolderPath('UserProfile')) 'config.pro'
$wf=if($env:PTC_WF_ROOT){$env:PTC_WF_ROOT}else{Join-Path $env:APPDATA 'PTC\ProENGINEER\Wildfire\.wf'}
$maps=Join-Path $wf '.Settings\mapkeys.pro'
$reg=Join-Path $root 'protk.dat'
# Round-trip existing bytes, including localized mapkey definitions.
$encoding=[Text.Encoding]::GetEncoding(28591)
$begin='! BEGIN TreeFileRename'
$end='! END TreeFileRename'
function Update-Block($path,$body){
    $old=if(Test-Path -LiteralPath $path){$encoding.GetString([IO.File]::ReadAllBytes($path))}else{''}
    $pattern='(?ms)^'+[regex]::Escape($begin)+'\r?\n.*?^'+[regex]::Escape($end)+'(?:\r?\n|$)'
    $clean=[regex]::Replace([string]$old,$pattern,'')
    if(!$Uninstall -and $path -eq $maps -and $clean -match '(?im)^mapkey\s+\$F2(?:\s|$)'){
        throw 'F2 already has a user mapping. Choose which mapping to keep in Creo Mapkeys.'
    }
    if($Uninstall){$new=$clean}else{
        if($clean.Length -and !$clean.EndsWith([string][char]10)){$clean+=[Environment]::NewLine}
        $new=$clean+$begin+[Environment]::NewLine+$body+[Environment]::NewLine+$end+[Environment]::NewLine
    }
    if($new -ceq $old){return}
    [IO.Directory]::CreateDirectory((Split-Path $path)) | Out-Null
    $tmp=$path+'.'+[guid]::NewGuid().ToString('N')+'.tmp'
    [IO.File]::WriteAllText($tmp,$new,$encoding)
    if(Test-Path -LiteralPath $path){
        [IO.File]::Replace($tmp,$path,($path+'.before-tree-rename-'+(Get-Date -Format yyyyMMddHHmmssfff)))
    }else{[IO.File]::Move($tmp,$path)}
}
if(!$Uninstall){
    if(!(Test-Path "$root\bin\TreeFileRename.dll")){throw 'Missing plugin DLL.'}
    $data=@("NAME TreeFileRename","STARTUP dll","EXEC_FILE $root\bin\TreeFileRename.dll","TEXT_DIR $root\text","REVISION 24","END")
    [IO.File]::WriteAllLines($reg,$data,[Text.Encoding]::ASCII)
}
Update-Block $maps ('mapkey $F2 @MAPKEY_LABELStage File Rename;~ Command '+[char]96+'TreeFileRename'+[char]96+';')
Update-Block $config "protkdat $reg"
Write-Output "$config / $maps"


