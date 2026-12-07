$ErrorActionPreference = 'Stop'

$batchFile = Join-Path $PSScriptRoot 'run_all_tests.bat'
$commandProcessor = $env:ComSpec

if ([string]::IsNullOrWhiteSpace($commandProcessor)) {
    $commandProcessor = Join-Path $env:SystemRoot 'System32\cmd.exe'
}

# Start the batch file as a separate process. This avoids CTest's direct
# cmd.exe /c command-line parsing of CALL and nested quoting.
$arguments = @('/d', '/c', ('"' + $batchFile + '"'))
$process = Start-Process -FilePath $commandProcessor `
    -ArgumentList $arguments `
    -WorkingDirectory $PSScriptRoot `
    -Wait -PassThru -NoNewWindow

exit $process.ExitCode
