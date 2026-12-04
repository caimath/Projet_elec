param([string]$Compiler, [switch]$SyntaxOnly)
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot
[xml]$project=Get-Content -LiteralPath 'nbproject/configurations.xml' -Raw
$configuration=$project.configurationDescriptor.confs.conf | Select-Object -First 1
if (-not $Compiler) {
    $Compiler=Join-Path $env:ProgramFiles ('Microchip\xc8\v'+$configuration.toolsSet.languageToolchainVersion+'\bin\xc8-cc.exe')
}
if (-not (Test-Path -LiteralPath $Compiler)) { throw 'XC8 absent : fournir -Compiler ou ouvrir le projet dans MPLAB X.' }
$pack=$configuration.packs.pack
$packRoots=Get-ChildItem (Join-Path $env:ProgramFiles 'Microchip\MPLABX') -Directory | Sort-Object Name -Descending
$dfp=$null
foreach ($root in $packRoots) {
    $candidate=Join-Path $root.FullName ('packs\'+$pack.vendor+'\'+$pack.name+'\'+$pack.version+'\xc8')
    if (Test-Path -LiteralPath $candidate) { $dfp=$candidate; break }
}
if (-not $dfp) { throw 'Pack PIC18F-K_DFP absent. Installer le pack indique dans MPLAB.' }
$sources=@($project.configurationDescriptor.logicalFolder.logicalFolder | Where-Object { $_.name -eq 'SourceFiles' } | ForEach-Object { $_.itemPath })
$destination=Join-Path $PSScriptRoot 'dist\integration'
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$outputPath=Join-Path $destination 'station_meteo.elf'
$options=@(('-mcpu='+$configuration.toolsSet.targetDevice), ('-mdfp='+$dfp), '-std=c99', '-O1', '-Werror', '-ginhx32', '-o', $outputPath)
if ($SyntaxOnly) {
    foreach ($source in $sources) {
        $object=Join-Path $destination ([IO.Path]::GetFileNameWithoutExtension($source)+'.p1')
        & $Compiler ('-mcpu='+$configuration.toolsSet.targetDevice) ('-mdfp='+$dfp) -std=c99 -O1 -Werror -c $source -o $object
        if ($LASTEXITCODE -ne 0) { throw ('Compilation C PIC echouee : '+$source) }
    }
    Write-Output ('OK: '+$sources.Count+' sources C compilees pour '+$configuration.toolsSet.targetDevice+'. Liaison non executee.')
    exit 0
}
& $Compiler @options @sources
if ($LASTEXITCODE -ne 0) { throw 'Compilation PIC interrompue ; aucun nouveau firmware valide.' }
Get-Item -LiteralPath (Join-Path $destination 'station_meteo.hex') | Select-Object FullName,Length
