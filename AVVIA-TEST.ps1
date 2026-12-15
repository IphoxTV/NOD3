# NOD3 - test completo sul PC di Dario, un doppio click e basta.
# Produce REPORT-ULTIMO.zip (e REPORT-ULTIMO.txt) in questa cartella:
# quello e' l'unico file da caricare su Drive / mandare in chat a Brio.
# Niente micropatch: Brio risponde con un pacchetto unico aggiornato.

$ErrorActionPreference = 'Continue'
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path

function Test-Nod3Root([string]$Dir) {
    if (-not $Dir) { return $false }
    return (Test-Path (Join-Path $Dir 'tools\nod3.py')) -and
           (Test-Path (Join-Path $Dir 'tests\check_consistency.py')) -and
           (Test-Path (Join-Path $Dir 'examples\app\ledger.n3'))
}

# Estrazione annidata (nod3-attuale\nod3-attuale): se lo zip e' stato
# estratto dentro la vecchia cartella, la copia nuova e' quella interna.
# Preferiscila sempre quando e' una root NOD3 valida; altrimenti usa la
# cartella dello script, o il genitore se lo script sta in una sottocartella.
$NestedRoot = Join-Path $ScriptDir 'nod3-attuale'
$Nested2Root = Join-Path $NestedRoot 'nod3-attuale'
if (Test-Nod3Root $Nested2Root) {
    $Root = $Nested2Root
} elseif (Test-Nod3Root $NestedRoot) {
    $Root = $NestedRoot
} elseif (Test-Nod3Root $ScriptDir) {
    $Root = $ScriptDir
} elseif (Test-Nod3Root (Split-Path -Parent $ScriptDir)) {
    $Root = Split-Path -Parent $ScriptDir
} else {
    $Root = $ScriptDir
}
Set-Location $Root
$ReportDir = Join-Path $Root 'REPORT'
if (Test-Path $ReportDir) { Remove-Item $ReportDir -Recurse -Force }
New-Item -ItemType Directory -Path $ReportDir | Out-Null
$Started = Get-Date
$Summary = New-Object System.Collections.ArrayList
$script:Log = New-Object System.Text.StringBuilder

function Add-Log([string]$Text) {
    [void]$script:Log.AppendLine($Text)
    Write-Host $Text
}

function Invoke-Step {
    param([string]$Name, [string]$Exe, [string[]]$ArgList, [int]$TimeoutSec = 600)
    Add-Log ''
    Add-Log ("=== " + $Name + " ===")
    Add-Log ("CMD: " + $Exe + " " + ($ArgList -join ' '))
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $rc = -1; $out = ''
    try {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $Exe
        $psi.Arguments = ($ArgList | ForEach-Object {
            if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
        }) -join ' '
        $psi.WorkingDirectory = $Root
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.CreateNoWindow = $true
        $p = [System.Diagnostics.Process]::Start($psi)
        $outTask = $p.StandardOutput.ReadToEndAsync()
        $errTask = $p.StandardError.ReadToEndAsync()
        if (-not $p.WaitForExit($TimeoutSec * 1000)) {
            try { $p.Kill() } catch {}
            $out = $outTask.Result + $errTask.Result + "`n[TIMEOUT dopo $TimeoutSec s, processo ucciso]"
            $rc = 124
        } else {
            $out = $outTask.Result + $errTask.Result
            $rc = $p.ExitCode
        }
    } catch {
        $out = "ERRORE AVVIO: " + $_.Exception.Message
        $rc = 127
    }
    $sw.Stop()
    $secs = [math]::Round($sw.Elapsed.TotalSeconds, 2)
    if ($out) { Add-Log $out.TrimEnd() }
    $verdict = if ($rc -eq 0) { 'PASS' } else { 'FAIL' }
    Add-Log ("--- " + $Name + ": " + $verdict + " rc=" + $rc + " in " + $secs + " s")
    [void]$Summary.Add([pscustomobject]@{ Step = $Name; Esito = $verdict; Rc = $rc; Secondi = $secs })
    return $rc
}

Add-Log 'NOD3 REPORT PC'
Add-Log ('Data: ' + $Started.ToString('yyyy-MM-dd HH:mm:ss'))
Add-Log ('Cartella: ' + $Root)
if ($Root -ne $ScriptDir) {
    Add-Log ('NOTA: cartella annidata rilevata, uso la root interna: ' + $Root)
    Add-Log 'La prossima volta: cancella la vecchia nod3-attuale ed estrai lo zip in Download.'
}
if (-not (Test-Nod3Root $Root)) {
    Add-Log 'FAIL: root NOD3 non valida (mancano tools/nod3.py o test). Estrai nod3-attuale.zip in Download dopo aver cancellato la vecchia cartella nod3-attuale.'
}
try {
    $os = Get-CimInstance Win32_OperatingSystem
    $cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
    Add-Log ('Windows: ' + $os.Caption + ' ' + $os.Version)
    Add-Log ('CPU: ' + $cpu.Name + ' core=' + $cpu.NumberOfCores)
    Add-Log ('RAM GB: ' + [math]::Round($os.TotalVisibleMemorySize / 1MB, 1))
    Get-CimInstance Win32_VideoController | ForEach-Object { Add-Log ('GPU: ' + $_.Name) }
} catch { Add-Log ('Info sistema non lette: ' + $_.Exception.Message) }

# --- Python ---
$Python = $null; $PyArgs = @()
foreach ($cand in @(@('py', @('-3')), @('python', @()), @('python3', @()))) {
    $cmd = Get-Command $cand[0] -ErrorAction SilentlyContinue
    if ($cmd) {
        $v = & $cmd.Source @($cand[1] + @('--version')) 2>&1
        if ($LASTEXITCODE -eq 0) { $Python = $cmd.Source; $PyArgs = $cand[1]; Add-Log ('Python: ' + $Python + ' ' + $v); break }
    }
}
if (-not $Python) {
    Add-Log 'FAIL: Python non trovato (py/python/python3). Installa Python 3 e riprova.'
}

# --- Ambiente MSVC (vcvars64) ---
if (Get-Command cl -ErrorAction SilentlyContinue) {
    Add-Log 'MSVC: cl gia in PATH'
} else {
    $vcvars = $null
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $inst = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($inst) {
            $cand = Join-Path $inst 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $cand) { $vcvars = $cand }
        }
    }
    if (-not $vcvars) {
        foreach ($base in @('C:\Program Files\Microsoft Visual Studio', 'C:\Program Files (x86)\Microsoft Visual Studio')) {
            foreach ($ver in @('18', '2022', '2019')) {
                foreach ($ed in @('Community', 'Professional', 'Enterprise', 'BuildTools')) {
                    $cand = Join-Path $base "$ver\$ed\VC\Auxiliary\Build\vcvars64.bat"
                    if (Test-Path $cand) { $vcvars = $cand; break }
                }
                if ($vcvars) { break }
            }
            if ($vcvars) { break }
        }
    }
    if ($vcvars) {
        Add-Log ('MSVC: carico ' + $vcvars)
        $envDump = cmd /c "`"$vcvars`" >nul 2>&1 && set"
        foreach ($line in $envDump) {
            if ($line -match '^([^=]+)=(.*)$') { Set-Item -Path ("Env:" + $matches[1]) -Value $matches[2] }
        }
    } else {
        Add-Log 'FAIL: vcvars64.bat non trovato. Serve Visual Studio / Build Tools con C++.'
    }
}
if (Get-Command cl -ErrorAction SilentlyContinue) {
    $clv = cmd /c 'cl 2>&1' | Select-Object -First 1
    Add-Log ('cl: ' + $clv)
} else { Add-Log 'cl: NON TROVATO' }
if (Get-Command nvidia-smi -ErrorAction SilentlyContinue) {
    Add-Log ('nvidia-smi: ' + ((& nvidia-smi -L 2>&1) -join ' | '))
}

if ($Python) {
    $py = { param([string[]]$a) @($PyArgs + $a) }
    # --- Gate ---
    Invoke-Step 'consistency' $Python (& $py @('tests/check_consistency.py')) 300 | Out-Null
    foreach ($t in @('test_frame_descriptor', 'test_typed_dispatch', 'test_gc_direct_mark',
                     'test_sort_keyed', 'test_rope_concat', 'test_strlist_op')) {
        Invoke-Step $t $Python (& $py @("tests/perf-runtime/$t.py")) 600 | Out-Null
    }
    Invoke-Step 'runtime_split' $Python (& $py @('tests/runtime_split_integration.py')) 600 | Out-Null
    Invoke-Step 'compile_time_policy' $Python (& $py @('tests/compile_time_policy_integration.py')) 600 | Out-Null
    Invoke-Step 'general_regression' $Python (& $py @('tests/general_regression.py')) 900 | Out-Null
    Invoke-Step 'try60' $Python (& $py @('tools/try60.py')) 300 | Out-Null

    # --- App vere (headless + GPU + audio + clipboard) ---
    Invoke-Step 'ledger_headless' $Python (& $py @('tools/nod3.py', 'run', 'examples/app/ledger.n3', 'headless', 'REPORT/ledger.db', 'REPORT/ledger.png')) 600 | Out-Null
    Invoke-Step 'studio_headless' $Python (& $py @('tools/nod3.py', 'run', 'examples/app/studio.n3', 'headless', 'REPORT/studio')) 600 | Out-Null
    Invoke-Step 'island_headless' $Python (& $py @('tools/nod3.py', 'run', 'examples/app/island.n3', 'headless', 'REPORT/island.png')) 600 | Out-Null
    Invoke-Step 'island_gpu_600' $Python (& $py @('tools/nod3.py', 'run', 'examples/app/island_gpu_wgl.n3', '600')) 600 | Out-Null
    Invoke-Step 'ledger_audio' $Python (& $py @('tools/nod3.py', 'run', 'examples/app/ledger_audio_winmm.n3', 'REPORT/ledger.wav')) 300 | Out-Null
    Invoke-Step 'studio_clipboard' $Python (& $py @('tools/nod3.py', 'run', 'examples/app/studio.n3', 'clipboard-test')) 300 | Out-Null

    # --- Bench NOD3 vs Python (mediana di 3, output confrontato) ---
    Add-Log ''
    Add-Log '=== bench_nod3_vs_python ==='
    $benchDir = Join-Path $ReportDir 'bench'
    New-Item -ItemType Directory -Path $benchDir | Out-Null
    foreach ($task in @(@('fib', '32'), @('loop', '30000000'), @('closure', '10000000'), @('matmul', '220'))) {
        $name = $task[0]; $n = $task[1]
        $exe = Join-Path $benchDir ($name + '.exe')
        $buildRc = Invoke-Step ("bench_build_" + $name) $Python (& $py @('tools/nod3.py', 'build', "bench/perf4/$name.n3", '-o', $exe)) 300
        if ($buildRc -ne 0) { continue }
        $times = @{ nod3 = @(); python = @() }; $outs = @{}
        foreach ($lang in @('nod3', 'python')) {
            for ($i = 0; $i -lt 3; $i++) {
                $sw = [System.Diagnostics.Stopwatch]::StartNew()
                if ($lang -eq 'nod3') { $o = & $exe $n 2>&1 } else { $o = & $Python @($PyArgs + @("bench/perf4/$name.py", $n)) 2>&1 }
                $sw.Stop()
                $times[$lang] += $sw.Elapsed.TotalSeconds
                $outs[$lang] = ($o -join ' ').Trim()
            }
        }
        $med = { param($a) ($a | Sort-Object)[1] }
        $tn = & $med $times.nod3; $tp = & $med $times.python
        $same = if ($outs.nod3 -eq $outs.python) { 'output uguale' } else { 'OUTPUT DIVERSO nod3=[' + $outs.nod3 + '] python=[' + $outs.python + ']' }
        Add-Log ('BENCH ' + $name + '(' + $n + '): NOD3 ' + [math]::Round($tn, 3) + ' s, Python ' +
                 [math]::Round($tp, 3) + ' s, rapporto ' + [math]::Round($tp / $tn, 2) + 'x, ' + $same)
    }
}

# --- Report unico ---
$elapsed = [math]::Round(((Get-Date) - $Started).TotalSeconds, 1)
$header = New-Object System.Text.StringBuilder
[void]$header.AppendLine('NOD3 REPORT PC - ' + $Started.ToString('yyyy-MM-dd HH:mm:ss') + ' - durata ' + $elapsed + ' s')
[void]$header.AppendLine('')
[void]$header.AppendLine('RIEPILOGO')
foreach ($s in $Summary) {
    [void]$header.AppendLine(('  ' + $s.Esito.PadRight(5) + $s.Step.PadRight(26) + 'rc=' + $s.Rc + '  ' + $s.Secondi + ' s'))
}
$fails = @($Summary | Where-Object { $_.Esito -eq 'FAIL' }).Count
[void]$header.AppendLine('')
[void]$header.AppendLine('TOTALE: ' + $Summary.Count + ' passi, ' + $fails + ' FAIL')
[void]$header.AppendLine('')
[void]$header.AppendLine('--- LOG COMPLETO ---')
$reportText = $header.ToString() + $script:Log.ToString()
$reportTxt = Join-Path $ReportDir 'REPORT.txt'
Set-Content -Path $reportTxt -Value $reportText -Encoding UTF8
Copy-Item $reportTxt (Join-Path $Root 'REPORT-ULTIMO.txt') -Force

# Zip leggero: report + screenshot, niente exe/db/cache
$zipPath = Join-Path $Root 'REPORT-ULTIMO.zip'
if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
$toZip = @(Get-ChildItem $ReportDir -File | Where-Object { $_.Extension -in @('.txt', '.png', '.log') } | ForEach-Object { $_.FullName })
if ($toZip.Count -gt 0) {
    Compress-Archive -Path $toZip -DestinationPath $zipPath -Force
}
Write-Host ''
Write-Host ('FATTO in ' + $elapsed + ' s - ' + $Summary.Count + ' passi, ' + $fails + ' FAIL')
Write-Host ('Report da mandare a Brio: ' + $zipPath)
try { Start-Process explorer.exe -ArgumentList ('/select,"' + $zipPath + '"') } catch {}
