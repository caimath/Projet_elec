param([string]$Compiler, [Alias('Suite')][string]$SuiteName)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
if (-not $Compiler) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsRoot) { throw 'Compilateur MSVC absent. Installer les Build Tools C/C++ ou fournir -Compiler.' }
    $vc = (Get-ChildItem (Join-Path $vsRoot 'VC\Tools\MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
    $sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
    $sdkVersion = (Get-ChildItem (Join-Path $sdk 'Include') -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'ucrt') } | Sort-Object Name -Descending | Select-Object -First 1).Name
    $env:INCLUDE = "$vc\include;$sdk\Include\$sdkVersion\ucrt;$sdk\Include\$sdkVersion\shared;$sdk\Include\$sdkVersion\um"
    $env:LIB = "$vc\lib\x64;$sdk\Lib\$sdkVersion\ucrt\x64;$sdk\Lib\$sdkVersion\um\x64"
    $env:PATH = "$vc\bin\Hostx64\x64;" + $env:PATH
    $Compiler = Join-Path $vc 'bin\Hostx64\x64\cl.exe'
}
$outputDirectory = Join-Path $PSScriptRoot 'bin'
New-Item -ItemType Directory -Force -Path $outputDirectory | Out-Null
$suites = @(
    @{Name='record'; Sources=@('tests/test_record.c','record.c')},
    @{Name='acquisition'; Sources=@('tests/test_acquisition.c','acquisition.c','time_service.c')},
    @{Name='storage'; Sources=@('tests/test_storage.c','datalogger.c','record.c','session.c')},
    @{Name='sensor_codec'; Sources=@('tests/test_sensor_codec.c','sensor_codec.c','time_service.c')},
    @{Name='integration'; Sources=@('tests/test_integration.c','acquisition.c','acquisition_drivers.c','group_sensors.c','sensor_codec.c','time_service.c','datalogger.c','record.c','session.c')},
    @{Name='ui'; Sources=@('tests/test_ui.c')},
    @{Name='i2c_bus'; Sources=@('tests/test_i2c_bus.c','i2c_bus.c')},
    @{Name='uart1'; Sources=@('tests/test_uart1.c','uart1.c')},
    @{Name='serial_protocol'; Sources=@('tests/test_serial_protocol.c','serial_protocol.c','datalogger.c','record.c','session.c')}
)
if ($SuiteName) {
    $suites = @($suites | Where-Object { $_.Name -eq $SuiteName })
    if ($suites.Count -eq 0) { throw ('Suite inconnue : ' + $SuiteName) }
}
foreach ($suite in $suites) {
    $executable = Join-Path $outputDirectory ($suite.Name + '.exe')
    & $Compiler /nologo /W4 /WX /std:c11 /I. /Itests/include @($suite.Sources) "/Fe:$executable" "/Fo:$outputDirectory\" /link /INCREMENTAL:NO
    if ($LASTEXITCODE -ne 0) { throw ('Compilation echouee : ' + $suite.Name) }
    $startInfo = [System.Diagnostics.ProcessStartInfo]::new($executable)
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::Start($startInfo)
    if (-not $process.WaitForExit(30000)) {
        $process.Kill()
        throw ('Test bloque plus de 30 secondes : ' + $suite.Name)
    }
    $process.StandardOutput.ReadToEnd() | Write-Output
    $process.StandardError.ReadToEnd() | Write-Output
    if ($process.ExitCode -ne 0) { throw ('Test echoue : ' + $suite.Name) }
}
