#Requires -Version 5.1
<#
    selftest_p4.ps1 -- P4 评估与统计自测

    覆盖：
      1) 评估协议：eps=0、100 回合、成功率与 BFS 口径文本；
      2) 同 seed 两次 --batch 的 CSV 与 Q 表存档逐字一致（评估序列可复现；
         "评估不写 Q 表"另有编译期保证：evaluate() 收 const QTable&，见 evaluator.h:26）；
      3) CSV 表头逐字等于 20 列定义，map_id / bfs_steps / episodes / path 正确；
      4) 不同 seed 的 CSV 行不同（seed 列是身份，不是装饰）；
      5) 两口径：unreachable 成功率 0 / truncated 100 / avg_steps_all 200 / bfs -1；
      6) 边界：start_is_goal 成功率 1 / 步数 0 / bfs 0，不崩不死循环；
      7) scripts\sweep.ps1 跑 5 seed → <case>\<map>\result_s*.csv 分层目录齐全；
        7b) sweep 批次目录写出 run_meta.txt（源码 commit / exe 哈希 / 输入图哈希 / 完整命令行）；
      8) scripts\summarize.ps1 汇总：n_seeds=5、seeds 列、eval_success_mean=1.0000、
         step_ratio_mean=1.0000、in_main_mean=1；
      9) summary.md 含「主表均值」段（报告可直接引用）；
     10) 重复 seed → note 标 duplicate-seed，n_seeds 不虚增；
     11) 空批次 / 表头漂移 → 退出码 1（不静默产出错表）；
     12) 菜单 6 未训练 → 提示「Q 表尚未训练/加载」，不崩；
     13) 菜单 2→6：统计的 [评估] 行与训练后评估逐字一致（同 evalRng 起点）；
     14) 菜单 2→4→5→6：存档 round-trip 后统计结果与训练后一致。
    共 16 条断言。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\selftest_p4.ps1
    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [string] $Exe = ".\build\robot.exe",
  [string] $Config = ".\configs\baseline.txt",
  [string] $WorkDir = ".\results\_selftest_p4"
)

$ErrorActionPreference = 'Continue'
try {
  [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
}
catch {
}
$script:failed = 0

function Write-Result {
  param([bool] $Ok, [string] $Name, [string] $Detail = '')
  if ($Ok) {
    Write-Host "[PASS] $Name" -ForegroundColor Green
  }
  else {
    Write-Host "[FAIL] $Name  $Detail" -ForegroundColor Red
    $script:failed++
  }
}

function Read-CsvRows {
  param([string] $Path)
  # 必须用逗号返回外层数组：直接 return @(...) 在只有一行时会被展开成单个
  # PSCustomObject，而 PowerShell 5.1 里 $obj.Count 是 $null，.Count -eq 1 会静默失败。
  $items = @(Import-Csv -LiteralPath $Path -Encoding UTF8)
  return , $items
}

# 菜单类断言要喂 stdin：PowerShell 5.1 用管道喂原生命令会在开头带 BOM，
# 所以统一走 cmd 重定向 + 临时文件（同 selftest_p3.ps1 的 Invoke-WithInput）。
function Invoke-WithInput {
  param([string] $FilePath, [string] $Arguments, [string] $InputText)
  $stdinFile = [System.IO.Path]::GetTempFileName()
  $stdoutFile = [System.IO.Path]::GetTempFileName()
  try {
    [System.IO.File]::WriteAllText($stdinFile, $InputText, [System.Text.UTF8Encoding]::new($false))
    $commandLine = '"' + $FilePath + '" ' + $Arguments +
                   ' < "' + $stdinFile + '" > "' + $stdoutFile + '" 2>&1'
    & cmd.exe /c $commandLine | Out-Null
    $exitCode = $LASTEXITCODE
    $output = [System.IO.File]::ReadAllText($stdoutFile, [System.Text.UTF8Encoding]::new($false))
    return @{ ExitCode = $exitCode; Output = $output }
  }
  finally {
    Remove-Item -LiteralPath $stdinFile, $stdoutFile -Force -ErrorAction SilentlyContinue
  }
}

if (-not (Test-Path -LiteralPath $Exe -PathType Leaf)) {
  Write-Host "[ERROR] executable not found: $Exe (run build.bat first)" -ForegroundColor Red
  exit 1
}
if (-not (Test-Path -LiteralPath $Config -PathType Leaf)) {
  Write-Host "[ERROR] config not found: $Config" -ForegroundColor Red
  exit 1
}

# 递归删除前先确认 WorkDir 在 results\ 之下（同 selftest_p1/p3）。
$resultsRoot = [System.IO.Path]::GetFullPath((Join-Path (Get-Location) 'results'))
$workRoot = [System.IO.Path]::GetFullPath($WorkDir)
$resultsPrefix = $resultsRoot.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
if (-not $workRoot.StartsWith($resultsPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
  Write-Host "[ERROR] -WorkDir 必须位于 $resultsRoot 之下：$workRoot" -ForegroundColor Red
  exit 1
}
if (Test-Path -LiteralPath $WorkDir) {
  Remove-Item -LiteralPath $WorkDir -Recurse -Force
}
New-Item -ItemType Directory -Path $WorkDir -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $WorkDir 'cfg') -Force | Out-Null
Copy-Item -LiteralPath $Config -Destination (Join-Path $WorkDir 'cfg\baseline.txt') -Force

# 1. 评估协议文本
$out = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--train' '--seed=1' 2>&1 | Out-String)
$code = $LASTEXITCODE
$ok = ($code -eq 0) -and $out.Contains('[评估] 100 回合（eps=0，不更新 Q）') -and
      $out.Contains('成功率 100.0% (100/100)') -and $out.Contains('step_ratio = 1.000') -and
      $out.Contains('最短路 7 步')
Write-Result $ok 'baseline：评估 100 回合 eps=0、成功率 100%、step_ratio=1.000' "exit=$code"

# 2. 可复现：同 seed 的 CSV / Q 表逐字一致
$csvA = Join-Path $WorkDir 'rep_a.csv'
$qA = Join-Path $WorkDir 'rep_a_q.txt'
$csvB = Join-Path $WorkDir 'rep_b.csv'
$qB = Join-Path $WorkDir 'rep_b_q.txt'
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--batch' '--seed=3' "--csv=$csvA" "--save-q=$qA" *> (Join-Path $WorkDir 'rep_a.log')
$codeA = $LASTEXITCODE
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--batch' '--seed=3' "--csv=$csvB" "--save-q=$qB" *> (Join-Path $WorkDir 'rep_b.log')
$codeB = $LASTEXITCODE
$sameCsv = ([System.IO.File]::ReadAllText($csvA) -ceq [System.IO.File]::ReadAllText($csvB))
$sameQ = ([System.IO.File]::ReadAllText($qA) -ceq [System.IO.File]::ReadAllText($qB))
Write-Result (($codeA -eq 0) -and ($codeB -eq 0) -and $sameCsv -and $sameQ) `
  '同 seed 两次 --batch：CSV 与 Q 表存档逐字一致' "exit=$codeA/$codeB"

# 3. CSV 20 列
$expectedHeader = 'seed,map_id,episodes,alpha,gamma,epsilon,epsilon_min,epsilon_decay,max_steps,' +
  'max_steps_multiplier,step_reward,goal_reward,wall_reward,train_success_rate,eval_success_rate,' +
  'avg_steps_on_success,avg_steps_all,truncated_count,bfs_steps,path'
$headerLine = (Get-Content -LiteralPath $csvA -TotalCount 1)
$rowsA = Read-CsvRows $csvA
$rowA = $rowsA[0]
$pathOk = ($rowA.path -match '^[UDLR](;[UDLR])*$')
$ok = ($headerLine -ceq $expectedHeader) -and ($rowsA.Count -eq 1) -and
      ($rowA.map_id -eq 'baseline') -and ([int]$rowA.bfs_steps -eq 7) -and
      ([int]$rowA.episodes -eq 2000) -and ([double]$rowA.eval_success_rate -eq 1.0) -and $pathOk
Write-Result $ok 'CSV：20 列表头逐字一致，map_id/bfs_steps/episodes/path 正确' `
  "cols=$((($headerLine -split ',').Count)) path=$($rowA.path)"

# 4. 不同 seed 的行不共享身份
$csvC = Join-Path $WorkDir 'rep_s2.csv'
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--batch' '--seed=2' "--csv=$csvC" *> (Join-Path $WorkDir 'rep_s2.log')
$codeC = $LASTEXITCODE
$rowsC = Read-CsvRows $csvC
$ok = ($codeC -eq 0) -and ($rowsC.Count -eq 1) -and ([int]$rowsC[0].seed -eq 2) -and
      (((Get-Content -LiteralPath $csvC -TotalCount 2) -join "`n") -cne
       ((Get-Content -LiteralPath $csvA -TotalCount 2) -join "`n"))
Write-Result $ok 'seed=2 与 seed=3 的 CSV 行不同（seed 列即身份）' "exit=$codeC"

# 5. 两口径：不可达
$csvEdge = Join-Path $WorkDir 'unreachable.csv'
& $Exe "--config=$Config" '--map=data\maps\_edge\unreachable.txt' '--batch' '--seed=1' `
  '--set' 'train_episodes=20' "--csv=$csvEdge" *> (Join-Path $WorkDir 'unreachable.log')
$codeEdge = $LASTEXITCODE
$rEdge = @(Read-CsvRows $csvEdge)[0]
$ok = ($codeEdge -eq 0) -and ([double]$rEdge.eval_success_rate -eq 0.0) -and
      ([int]$rEdge.truncated_count -eq 100) -and ([double]$rEdge.avg_steps_on_success -eq 0.0) -and
      ([double]$rEdge.avg_steps_all -eq 200.0) -and ([int]$rEdge.bfs_steps -eq -1)
Write-Result $ok 'unreachable：成功率 0 / 截断 100 / avg_steps_all 200 / bfs -1' "exit=$codeEdge"

# 6. 边界：起终同格
$csvSingle = Join-Path $WorkDir 'start_is_goal.csv'
& $Exe "--config=$Config" '--map=data\maps\_edge\start_is_goal.txt' '--batch' '--seed=1' `
  '--set' 'train_episodes=20' "--csv=$csvSingle" *> (Join-Path $WorkDir 'start_is_goal.log')
$codeSingle = $LASTEXITCODE
$rSingle = @(Read-CsvRows $csvSingle)[0]
$ok = ($codeSingle -eq 0) -and ([double]$rSingle.eval_success_rate -eq 1.0) -and
      ([double]$rSingle.avg_steps_on_success -eq 0.0) -and ([double]$rSingle.avg_steps_all -eq 0.0) -and
      ([int]$rSingle.truncated_count -eq 0) -and ([int]$rSingle.bfs_steps -eq 0)
Write-Result $ok 'start_is_goal：成功率 1 / 0 步 / bfs 0 / 无截断' "exit=$codeSingle"

# 7. sweep：5 seed 分层目录
$sweepRoot = Join-Path $WorkDir 'sweep'
$sweepOut = (& powershell -ExecutionPolicy Bypass -File scripts\sweep.ps1 `
    -ConfigDir (Join-Path $WorkDir 'cfg') -Maps '.\data\maps\baseline.txt' `
    -Seeds '1,2,3,4,5' -OutRoot $sweepRoot -Tag selftest 2>&1 | Out-String)
$sweepCode = $LASTEXITCODE
$outputLines = @(($sweepOut -split "`r?`n") | Where-Object { $_ -match '^\[output\]' })
$batchDir = ''
if ($outputLines.Count -gt 0) {
  $batchDir = ($outputLines[$outputLines.Count - 1] -replace '^\[output\]\s*', '').Trim()
}
$batchOk = ($sweepCode -eq 0) -and ($batchDir -ne '') -and
           (Test-Path -LiteralPath $batchDir -PathType Container)
$csvFiles = @()
if ($batchOk) {
  $mapOutDir = Join-Path $batchDir 'baseline\baseline'
  if (Test-Path -LiteralPath $mapOutDir -PathType Container) {
    $csvFiles = @(Get-ChildItem -LiteralPath $mapOutDir -Filter 'result_s*.csv' -File)
  }
}
Write-Result ($batchOk -and ($csvFiles.Count -eq 5)) `
  'sweep：5 seed → <case>\<map_id>\ 下 5 份 result_s*.csv' "exit=$sweepCode files=$($csvFiles.Count)"

# 7b. sweep 必须留下可追溯的运行记录：源码版本、exe 哈希、输入图哈希、完整命令行。
# 少任何一项，事后都无法区分「同一份源码重跑」与「换过代码/换过图」的批次。
$metaPath = Join-Path $batchDir 'run_meta.txt'
$metaText = ''
if ($batchOk -and (Test-Path -LiteralPath $metaPath -PathType Leaf)) {
  $metaText = (Get-Content -LiteralPath $metaPath -Raw -Encoding UTF8)
}
$metaOk = $metaText.Contains('src_commit') -and $metaText.Contains('exe_sha256') -and
          $metaText.Contains('command') -and $metaText.Contains('SHA-256 前 16 位') -and
          ($metaText -match 'baseline\.txt\s+[0-9A-F]{16}')
Write-Result $metaOk 'sweep：批次目录写出 run_meta.txt（commit / exe 哈希 / 地图哈希 / 命令行）' `
  "meta=$metaPath"

# 8/9. summarize：均值与主表
$sumRows = @()
$sumCode = -1
$sumOut = ''
$summaryCsv = ''
$summaryMd = ''
if ($batchOk) {
  $sumOut = (& powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir $batchDir 2>&1 | Out-String)
  $sumCode = $LASTEXITCODE
  $summaryCsv = Join-Path $batchDir 'summary.csv'
  $summaryMd = Join-Path $batchDir 'summary.md'
  if (Test-Path -LiteralPath $summaryCsv -PathType Leaf) { $sumRows = Read-CsvRows $summaryCsv }
}
$ok = ($sumCode -eq 0) -and ($sumRows.Count -eq 1)
if ($ok) {
  $s = $sumRows[0]
  $ok = ($s.map_id -eq 'baseline') -and ($s.n_seeds -eq '5') -and ($s.seeds -eq '1/2/3/4/5') -and
        ([double]$s.eval_success_mean -eq 1.0) -and ([double]$s.step_ratio_mean -eq 1.0) -and
        ($s.in_main_mean -eq '1') -and ([int]$s.bfs_steps -eq 7)
}
Write-Result $ok 'summarize：n_seeds=5、seeds=1/2/3/4/5、成功率 1.0000、ratio 1.0000、进主均值' `
  "exit=$sumCode rows=$($sumRows.Count)"

$ok = ($summaryMd -ne '') -and (Test-Path -LiteralPath $summaryMd -PathType Leaf) -and
      ((Get-Content -LiteralPath $summaryMd -Raw -Encoding UTF8).Contains('主表均值'))
Write-Result $ok 'summary.md 含「主表均值」段（可直接贴报告）' "md=$summaryMd"

# 10. 重复 seed 不虚增样本
$dupRoot = Join-Path $WorkDir 'dup'
$dupDir = Join-Path $dupRoot 'caseX\baseline'
New-Item -ItemType Directory -Path $dupDir -Force | Out-Null
Copy-Item -LiteralPath $csvA -Destination (Join-Path $dupDir 'result_s1.csv') -Force
Copy-Item -LiteralPath $csvA -Destination (Join-Path $dupDir 'result_s1_copy.csv') -Force
$dupOut = (& powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir $dupRoot 2>&1 | Out-String)
$dupCode = $LASTEXITCODE
$dupRows = Read-CsvRows (Join-Path $dupRoot 'summary.csv')
$d = $dupRows[0]
$ok = ($dupCode -eq 0) -and ($dupRows.Count -eq 1) -and ($d.n_seeds -eq '1') -and
      ($d.note -like '*duplicate-seed*') -and ($d.seeds -eq '3')
Write-Result $ok '重复 seed：n_seeds=1 且 note 标 duplicate-seed' "note=$($d.note)"

# 11. 异常批次：空目录 / 表头漂移
$emptyDir = Join-Path $WorkDir 'empty'
New-Item -ItemType Directory -Path $emptyDir -Force | Out-Null
$emptyOut = (& powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir $emptyDir 2>&1 | Out-String)
$emptyCode = $LASTEXITCODE
Write-Result (($emptyCode -eq 1) -and ($emptyOut.Contains('no result_s*.csv'))) `
  '空批次目录 → 退出码 1' "exit=$emptyCode"

$driftRoot = Join-Path $WorkDir 'drift'
$driftDir = Join-Path $driftRoot 'caseY\baseline'
New-Item -ItemType Directory -Path $driftDir -Force | Out-Null
$driftLines = @(Get-Content -LiteralPath $csvA)
$driftLines[0] = ($driftLines[0] -replace ',path$', '')
[System.IO.File]::WriteAllLines((Join-Path $driftDir 'result_s1.csv'), $driftLines,
  (New-Object System.Text.UTF8Encoding($false)))
$driftOut = (& powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir $driftRoot 2>&1 | Out-String)
$driftCode = $LASTEXITCODE
Write-Result (($driftCode -eq 1) -and ($driftOut.Contains('[FAIL]'))) `
  '表头少一列 → 退出码 1 并报 [FAIL]（不静默出错表）' "exit=$driftCode"

# 12/13/14. 菜单 6：统计（当前 Q 表评估）
$noTrain = Invoke-WithInput -FilePath $Exe -Arguments "--config=$Config --map=data\maps\baseline.txt" `
  -InputText "6`n`n0`n"
Write-Result (($noTrain.ExitCode -eq 0) -and $noTrain.Output.Contains('Q 表尚未训练/加载')) `
  '菜单 6 未训练：提示「Q 表尚未训练/加载」，不崩' "exit=$($noTrain.ExitCode)"

$trained = Invoke-WithInput -FilePath $Exe `
  -Arguments "--config=$Config --map=data\maps\baseline.txt --set train_episodes=200" `
  -InputText "2`n`n6`n`n0`n"
$trainedEvals = @(($trained.Output -split "`r?`n") | Where-Object { $_ -match '^\[评估\]' })
$ok = ($trained.ExitCode -eq 0) -and $trained.Output.Contains('[统计] map=') -and
      ($trainedEvals.Count -eq 2) -and ($trainedEvals[0] -ceq $trainedEvals[1])
Write-Result $ok '菜单 2→6：统计的 [评估] 行与训练后评估逐字一致' `
  "exit=$($trained.ExitCode) evals=$($trainedEvals.Count)"

# 菜单 4/5 写的是工程根的 q_table.txt：按字节备份/恢复，避免 UTF8 BOM 破坏存档首行。
$menuQ = 'q_table.txt'
$hadMenuQ = Test-Path -LiteralPath $menuQ
$backupBytes = $null
if ($hadMenuQ) { $backupBytes = [System.IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $menuQ).Path) }
$reloaded = Invoke-WithInput -FilePath $Exe `
  -Arguments "--config=$Config --map=data\maps\baseline.txt --set train_episodes=200" `
  -InputText "2`n`n4`n`n5`n`n6`n`n0`n"
$reloadEvals = @(($reloaded.Output -split "`r?`n") | Where-Object { $_ -match '^\[评估\]' })
$ok = ($reloaded.ExitCode -eq 0) -and $reloaded.Output.Contains('[存档] 已加载 q_table.txt') -and
      ($reloadEvals.Count -eq 2) -and ($reloadEvals[0] -ceq $reloadEvals[1]) -and
      ($trainedEvals.Count -eq 2) -and ($reloadEvals[0] -ceq $trainedEvals[0])
Write-Result $ok '菜单 2→4→5→6：存档 round-trip 后统计结果与训练后一致' `
  "exit=$($reloaded.ExitCode) evals=$($reloadEvals.Count)"
if ($hadMenuQ) {
  [System.IO.File]::WriteAllBytes((Resolve-Path -LiteralPath $menuQ).Path, $backupBytes)
}
else {
  Remove-Item -LiteralPath $menuQ -Force -ErrorAction SilentlyContinue
}

# 汇总
if ($script:failed -eq 0) {
  Write-Host '[done ] 全部通过' -ForegroundColor Green
  exit 0
}
Write-Host "[done ] $($script:failed) failed" -ForegroundColor Red
exit 1
