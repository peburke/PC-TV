# Fetch only the NGX dependencies used by PC TV from NVIDIA's repository.
$ErrorActionPreference = 'Stop'
$revision = '9981c6350dc58c0ce21f024fd65e31e851c31689'
$files = @{
    'include/nvsdk_ngx.h' = 'DC38E7467CF415379C9D12AE1B6E4A494C453ED92720FB53E92AECB523E7B848'
    'include/nvsdk_ngx_defs.h' = 'EA23F33497CD274860D1C25A97644FCE807DCB0037C594547203343103FAD03E'
    'include/nvsdk_ngx_params.h' = '943BC8CC5CDAE03B6303016FBAD3183636F2335AE27A2D18776798C3B4EFABBC'
    'lib/Windows_x86_64/x64/nvsdk_ngx_s.lib' = '7B9A5239C1145AF5F645AB472AA066F9EA79DB36AC819562312AAE69D65F3765'
}
$directory = Join-Path $PSScriptRoot 'ngx'
New-Item -ItemType Directory -Force -Path $directory | Out-Null
foreach ($source in $files.Keys) {
    $path = Join-Path $directory (Split-Path $source -Leaf)
    if (Test-Path -LiteralPath $path) {
        if ((Get-FileHash -LiteralPath $path).Hash -ne $files[$source]) {
            throw "Unexpected existing file. Review it before replacing $path"
        }
        continue
    }
    $temp = Join-Path $directory ([IO.Path]::GetRandomFileName())
    try {
        Invoke-WebRequest -UseBasicParsing -Uri "https://raw.githubusercontent.com/NVIDIA/DLSS/$revision/$source" -OutFile $temp
        if ((Get-FileHash -LiteralPath $temp).Hash -ne $files[$source]) { throw "Hash mismatch for $source" }
        Move-Item -LiteralPath $temp -Destination $path
    } finally {
        if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
    }
}
Write-Host 'NGX files verified.'
