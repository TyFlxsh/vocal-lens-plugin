# Runs a test program in several processes at once and fails if one of them fails.
#   run_parallel.ps1 -Exe <exe>                              the tests shared out to five processes (engine and chain tests)
#   run_parallel.ps1 -Exe <exe> -Before <folder> -Names a,b  one process for each name (window)
param([string] $Exe, [string] $Before = '', [string[]] $Names = @('#0/5', '#1/5', '#2/5', '#3/5', '#4/5'), [int] $AtOnce = 5)
$left = [System.Collections.Queue]::new(@($Names)); $running = @(); $bad = 0
while ($left.Count -or $running.Count) {
    while ($left.Count -and $running.Count -lt $AtOnce) {
        $n = $left.Dequeue(); $f = [IO.Path]::GetTempFileName()
        $words = @(if ($Before) { "`"$Before`"" }) + "`"$n`""
        $p = Start-Process $Exe -ArgumentList $words -RedirectStandardOutput $f -NoNewWindow -PassThru; $null = $p.Handle
        $running += [pscustomobject]@{ P = $p; F = $f; N = $n }
    }
    $done = @($running | Where-Object { $_.P.HasExited })
    foreach ($r in $done) {
        Get-Content $r.F | Where-Object { $_ -match '^(ok|FAIL|\s)' }
        if ($r.P.ExitCode) { $bad++; Write-Host "part '$($r.N)' ended with $($r.P.ExitCode)" }
        Remove-Item $r.F -ErrorAction SilentlyContinue      # a virus scanner may still hold it
    }
    $running = @($running | Where-Object { $done -notcontains $_ })
    Start-Sleep -Milliseconds 50
}
if ($bad) { Write-Host 'SOME TESTS FAILED'; exit 1 } else { Write-Host 'all passed'; exit 0 }
