#Requires -Version 7.2
param([string]$Zig = 'zig.exe',[switch]$PrepareBinding,[string]$Inf2Cat='Inf2Cat.exe')
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force build | Out-Null
    & $Zig cc -std=c11 -Wall -Wextra -Werror -Os -I../radiocommon/include main.c -lsetupapi -lwinusb -lcrypt32 -lbcrypt -liphlpapi -lwinmm -o build/nekodrop-radio-aic.exe
    if ($LASTEXITCODE) { throw 'C compilation failed' }
    & .\build\nekodrop-radio-aic.exe --self-test
    if ($LASTEXITCODE) { throw 'AIC self-test failed' }
    if($PrepareBinding){
        $package=New-Item -ItemType Directory -Force build\package
        $unexpected=Get-ChildItem -LiteralPath $package.FullName -Force | Where-Object Name -notin 'aic-lab.inf','aic-lab.cat'
        if($unexpected){throw 'Unexpected files in build/package'}
        $text=([IO.File]::ReadAllLines("$PWD\driver\aic-lab.inf") -join "$([char]13)$([char]10)") + "$([char]13)$([char]10)"
        [IO.File]::WriteAllText("$package\aic-lab.inf",$text,[Text.Encoding]::ASCII)
        if((Get-FileHash "$package\aic-lab.inf").Hash -ne '4486C5F707F9D2D139A60875A56D5FFE4443F900E05795E34CF006F4D8159DFE'){throw 'Unexpected device INF'}
        & $Inf2Cat "/driver:$package" /os:10_X64 /uselocaltime
        if($LASTEXITCODE -or !(Test-Path "$package\aic-lab.cat")){throw 'Driver catalog check failed'}
    }
} finally { Pop-Location }
