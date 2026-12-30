$ErrorActionPreference = "Stop"
$exe = Join-Path $PSScriptRoot 'SessionServer.exe'
$room = Get-Random -Minimum 100000 -Maximum 999999
$server = Start-Process $exe -ArgumentList "127.0.0.1 $room" -PassThru -NoNewWindow
$clients = @()
try {
    Start-Sleep -Milliseconds 500
    if ($server.HasExited) { throw "Server stopped. Check UDP port 27020." }
    foreach ($id in 1,2) {
        $clients += Start-Process $exe -ArgumentList "127.0.0.1 $room $id" -PassThru -NoNewWindow
    }
    foreach ($client in $clients) {
        if (!$client.WaitForExit(8000) -or $client.ExitCode -ne 0) { throw "Probe failed" }
    }
    if ($server.HasExited) { throw "Unexpected server exit" }
    Write-Host "PASS - two synthetic clients exchanged poses on this PC."
} finally {
    foreach ($p in ($clients + @($server))) {
        if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() }
    }
}
