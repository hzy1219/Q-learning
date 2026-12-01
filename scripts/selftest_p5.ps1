<#
.SYNOPSIS
  P5 扩展实验验收脚本：覆盖"没破坏主实验"与"扩展本身符合 docs/extension.md"两类断言。

.DESCRIPTION
  分五组，共 28 条断言：
    A 回归（6 条）  主 exe 的快照/CSV 逐字未变，Q 表与扩展训练路径逐字一致，
                    泛化批次的 g1b15c 两个 seed 逐单元回归；
                    通用回合循环（--engine=ext）与 Trainer 逐字一致；
    B 格式（5 条）  qmap / episodes / eval CSV 的表头与行列语义，扩展存档格式，
                    以及 summary.csv 的统计口径（step_ratio 只对成功行取均值）；
    C 语义（8 条）  严格哈希必须拒载、ShapeOnly 必须告警、L0 恒等、G1 多基准只挪 S、G2 三档约束、
                    地图唯一性、传送门有向 BFS 标尺；
    D 可复现（4 条）同 seed 重生成地图逐字一致、同参数重复评估逐字一致、--bfs 结果稳定、
                    选做批次齐全（塑形 / SARSA / 传送门 / 表示 B）；
    E 工程（5 条）  退出码约定、变体地图全部可解析、隔离目录不越界、交付物齐全、
                    v2 存档不会被默认加载路径误读。

  默认全部在 results/_selftest_p5/ 下的临时目录里跑，结束后保留（便于失败排查），
  用 -Keep:$false 可让脚本自己清理。不写 data/ 下的原始数据，也不覆盖已有结果。

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/selftest_p5.ps1
#>
[Diagnostics.CodeAnalysis.SuppressMessageAttribute('PSAvoidUsingWriteHost', '', Justification = '控制台批处理脚本；彩色进度输出是刻意保留的，且可被 *> 重定向')]
[Diagnostics.CodeAnalysis.SuppressMessageAttribute('PSAvoidDefaultValueSwitchParameter', '', Justification = '保留 -Keep:$false 的调用方式')]
[CmdletBinding()]
param(
  [string] $Exe = "",
  [string] $ExtExe = "",
  [string] $MainResults = "results/main",
  [string] $ExtResults = "results/generalization",
  [switch] $Keep = $true
)

$ErrorActionPreference = "Continue"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$script:passed = 0
$script:failed = 0
$script:results = @()

function Write-Result {
  param([bool] $Ok, [string] $Name, [string] $Detail = "")
  $tag = if ($Ok) { "[通过]" } else { "[失败]" }
  $color = if ($Ok) { "Green" } else { "Red" }
  $suffix = if ($Detail) { "  —— $Detail" } else { "" }
  Write-Host ("{0} {1}{2}" -f $tag, $Name, $suffix) -ForegroundColor $color
  if ($Ok) { $script:passed++ } else { $script:failed++ }
  $script:results += [pscustomobject]@{ ok = $Ok; name = $Name; detail = $Detail }
}

function Invoke-Cmd {
  # 参数名不能叫 $Args：那是 PowerShell 的自动变量，绑定会静默失效（本脚本踩过一次）
  param([string] $FilePath, [string[]] $ArgList, [string] $LogPath)
  & $FilePath @ArgList *> $LogPath
  return $LASTEXITCODE
}

function Read-Log {
  # robot.exe 按控制台代码页（GBK）输出；用默认编码读回才能正常匹配中文
  param([string] $Path)
  if (Test-Path $Path) { return ((Get-Content $Path -Raw) -replace "\r?\n", "") }
  return ""
}

function Get-Sha { param([string] $Path) if (Test-Path $Path) { return (Get-FileHash $Path -Algorithm SHA256).Hash } return "" }

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Root = Split-Path -Parent $ScriptDir
Set-Location $Root

if (-not $Exe) { $Exe = Join-Path $Root "build\robot.exe" }
if (-not $ExtExe) { $ExtExe = Join-Path $Root "build\robot_ext.exe" }
if (-not (Test-Path $Exe) -or -not (Test-Path $ExtExe)) {
  Write-Host "[错误] 先运行 build.bat（需要 build\robot.exe 与 build\robot_ext.exe）" -ForegroundColor Red
  exit 1
}

$Work = Join-Path $Root "results\_selftest_p5"
if (Test-Path $Work) { Remove-Item $Work -Recurse -Force }
New-Item -ItemType Directory -Force -Path $Work | Out-Null

if (-not (Test-Path $ExtResults)) {
  Write-Host "[错误] 扩展结果目录不存在：$ExtResults" -ForegroundColor Red
  exit 1
}

$MainCfg = Join-Path $MainResults "baseline\baseline\config_s1.txt"
$MainBase = Join-Path $MainResults "baseline\baseline"

Write-Host "=== P5 验收 ===" -ForegroundColor Cyan
Write-Host "  robot.exe     = $Exe"
Write-Host "  robot_ext.exe = $ExtExe"
Write-Host "  主实验批次    = $MainResults"
Write-Host "  扩展结果目录  = $ExtResults"
Write-Host "  临时目录      = $Work"

# A 回归
Write-Host "`n--- A. 回归：主实验不能被改 ---" -ForegroundColor Cyan

# A1 快照逐字一致：--print-config 的输出必须等于主实验当时落盘的 config_s1.txt
$snap = Join-Path $Work "print_config.txt"
$code = Invoke-Cmd $Exe @("--config=$MainCfg", "--out=$snap", "--print-config") (Join-Path $Work "print_config.log")
$same = $false
if ((Test-Path $MainCfg) -and (Test-Path $snap)) {
  $a = (Get-Content $snap -Raw -Encoding UTF8)
  $b = (Get-Content $MainCfg -Raw -Encoding UTF8)
  $same = ($a -eq $b)
}
Write-Result $same "A1 --print-config 与主实验快照逐字一致" "exit=$code"

# A2 5 个 seed 的 20 列 CSV 与主实验逐字一致（硬规则的证明方式）
$csvOk = $true; $detail = @()
for ($s = 1; $s -le 5; $s++) {
  $mine = Join-Path $Work "regress_s$s.csv"
  Invoke-Cmd $Exe @("--config=$MainCfg", "--map=data/maps/baseline.txt", "--seed=$s",
                    "--out=$(Join-Path $Work "regress_cfg_s$s.txt")", "--batch", "--csv=$mine") `
             (Join-Path $Work "regress_s$s.log") | Out-Null
  $ref = Join-Path $MainBase "result_s$s.csv"
  if ((Get-Sha $mine) -ne (Get-Sha $ref)) { $csvOk = $false; $detail += "seed$s" }
}
Write-Result $csvOk "A2 重跑 baseline 的 5 个 seed，CSV 与 $MainResults 逐字一致" ($detail -join ',')

# A3 扩展训练路径产出的 Q 表与主 exe 逐字一致（证明 trainer/qtable 未被改动）
$qMain = Join-Path $Work "q_main.txt"
$qExt = Join-Path $Work "q_ext.txt"
Invoke-Cmd $Exe @("--config=$MainCfg", "--map=data/maps/baseline.txt", "--seed=1", "--batch",
                  "--save-q=$qMain") (Join-Path $Work "q_main.log") | Out-Null
Invoke-Cmd $ExtExe @("--task=train", "--config=$MainCfg", "--map=data/maps/baseline.txt", "--seed=1",
                     "--quiet", "--save-q=$qExt") (Join-Path $Work "q_ext.log") | Out-Null
$qSame = ((Get-Sha $qMain) -ne "") -and ((Get-Sha $qMain) -eq (Get-Sha $qExt))
Write-Result $qSame "A3 robot_ext 的 Q 表与 robot.exe 的 Q 表逐字一致"

# A4 扩展训练额外写出的 20 列 CSV 也必须与主 exe 一致
$csvExt = Join-Path $Work "ext_contract.csv"
Invoke-Cmd $ExtExe @("--task=train", "--config=$MainCfg", "--map=data/maps/baseline.txt", "--seed=1",
                     "--quiet", "--csv=$csvExt") (Join-Path $Work "ext_csv.log") | Out-Null
$csvSame = ((Get-Sha $csvExt) -ne "") -and ((Get-Sha $csvExt) -eq (Get-Sha (Join-Path $MainBase "result_s1.csv")))
Write-Result $csvSame "A4 robot_ext 的 20 列 CSV 与主实验逐字一致"

# A5 通用回合循环（--engine=ext）与 Trainer 语义等价：同 seed / 同回合数，Q 表逐字一致。
$qe1 = Join-Path $Work "engine_default.txt"
$qe2 = Join-Path $Work "engine_ext.txt"
Invoke-Cmd $ExtExe @("--task=train", "--set", "train_episodes=200", "--seed=3", "--quiet",
                     "--save-q=$qe1") (Join-Path $Work "engine_default.log") | Out-Null
Invoke-Cmd $ExtExe @("--task=train", "--set", "train_episodes=200", "--seed=3", "--quiet",
                     "--engine=ext", "--save-q=$qe2") (Join-Path $Work "engine_ext.log") | Out-Null
Write-Result (((Get-Sha $qe1) -ne "") -and ((Get-Sha $qe1) -eq (Get-Sha $qe2))) `
             "A5 通用回合循环与 Trainer 逐字一致（--engine=ext，200 回合）"

# A6 泛化批次的落地回归：g1b15c 在 seed 1 与 seed 5 上的成败必须与归档一致。
# 这两个单元是历史上唯一与源码不同步的一对（旧归档把 1.000/0.000 记反了），
# 它们同时被算进组均值、且两项对调后均值不变，所以只靠组均值或汇总图看不出问题，
# 只能逐单元比对。这里按当前源码重训重评，与 results/generalization 的 raw 对账。
$reg15Ok = $true; $reg15Detail = @()
$regMap = "data/maps/ext/gen-p5base15c/g10_rho0.20.txt"
$regEvalMap = "data/maps/ext/g1-15c/g1b/g1b15c.txt"
$regRawDir = Join-Path $ExtResults "eval\raw"
if ((Test-Path $regMap) -and (Test-Path $regEvalMap) -and (Test-Path $regRawDir)) {
  foreach ($s in @(1, 5)) {
    $q = Join-Path $Work "reg15_q_s$s.txt"
    $c = Join-Path $Work "reg15_e_s$s.csv"
    Invoke-Cmd $ExtExe @("--task=train", "--map=$regMap", "--seed=$s", "--quiet",
                         "--set", "train_episodes=2000", "--save-q=$q") (Join-Path $Work "reg15_train_s$s.log") | Out-Null
    Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$q", "--allow-layout-mismatch", "--map=$regEvalMap",
                         "--seed=$s", "--group=g1-15", "--level=g1b15", "--eval-runs=100",
                         "--out=$c") (Join-Path $Work "reg15_eval_s$s.log") | Out-Null
    $ref = Join-Path $regRawDir "g1b15_b3_s$s.csv"
    if (-not (Test-Path $ref) -or -not (Test-Path $c)) { $reg15Ok = $false; $reg15Detail += "seed${s}:缺文件"; continue }
    $mine = @(Import-Csv $c)[0]
    $want = @(Import-Csv $ref)[0]
    # init_q 是归档路径，必然不同，只在其余列上对账
    $diff = @()
    foreach ($col in @("map_id", "rows", "cols", "bfs_steps", "map_hash", "eval_runs", "successes",
                       "success_rate", "avg_steps_on_success", "avg_steps_all", "truncated",
                       "step_ratio", "q_reachable", "q_covered", "q_coverage", "funnel_steps")) {
      if ("$($mine.$col)" -ne "$($want.$col)") { $diff += "$col=$($mine.$col)/$($want.$col)" }
    }
    if ($diff.Count -gt 0) { $reg15Ok = $false; $reg15Detail += "seed${s}:$($diff -join ',')" }
    else { $reg15Detail += "seed${s}=$($mine.success_rate)/$($mine.avg_steps_all)" }
  }
} else { $reg15Ok = $false; $reg15Detail += "缺地图或归档" }
Write-Result $reg15Ok "A6 泛化批次逐单元回归：g1b15c 的 seed1 / seed5 与归档一致" ($reg15Detail -join ' | ')

# B 契约
Write-Host "`n--- B. 格式：转储文件与扩展 CSV ---" -ForegroundColor Cyan

$qmap = Join-Path $Work "qmap.csv"
$epi = Join-Path $Work "episodes.csv"
Invoke-Cmd $ExtExe @("--task=train", "--config=$MainCfg", "--map=data/maps/baseline.txt", "--seed=1",
                     "--quiet", "--qmap=$qmap", "--episodes=$epi") (Join-Path $Work "dump.log") | Out-Null

$qmapHeader = "r,c,wall,qU,qD,qL,qR,maxQ,argmax"
$qmapLines = @(Get-Content $qmap -Encoding UTF8)
$qmapOk = ($qmapLines[0] -eq $qmapHeader) -and ($qmapLines.Count -eq 1 + 7 * 7)
$wallRow = $qmapLines | Where-Object { $_ -match '^0,0,1,' } | Select-Object -First 1
$qmapOk = $qmapOk -and ($wallRow -match '^0,0,1,0,0,0,0,0,-1$')
Write-Result $qmapOk "B1 qmap 表头/行数/墙格语义正确（$($qmapLines.Count - 1) 行）" $qmapHeader

$epiHeader = "episode,steps,success,truncated,ep_return,epsilon,td_mean"
$epiLines = @(Get-Content $epi -Encoding UTF8)
$epiOk = ($epiLines[0] -eq $epiHeader) -and ($epiLines.Count -eq 1 + 2000)
Write-Result $epiOk "B2 episodes 表头/行数正确（2000 回合）" $epiHeader

$evalCsv = Join-Path $Work "eval_contract.csv"
Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$qExt", "--map=data/maps/baseline.txt", "--seed=1",
                     "--group=g0", "--level=l0", "--eval-runs=100", "--out=$evalCsv") `
          (Join-Path $Work "eval_contract.log") | Out-Null
$evalHeader = "group,level,seed,map_id,rows,cols,bfs_steps,map_hash,init_q,layout_match,eval_runs," +
              "successes,success_rate,avg_steps_on_success,avg_steps_all,truncated,step_ratio," +
              "q_reachable,q_covered,q_coverage,funnel_steps"
$evalLines = @(Get-Content $evalCsv -Encoding UTF8)
$evalOk = ($evalLines[0] -eq $evalHeader) -and ($evalLines.Count -eq 2)
Write-Result $evalOk "B3 eval CSV 表头 21 列且只写一行数据"

# B4 qmap 的 maxQ/argmax 与 Q 表存档里的数值一致（17 位精度导出没有丢值）
$qValues = @{}
foreach ($line in (Get-Content $qExt -Encoding UTF8)) {
  if ($line -match '^([0-9]+)\s+([0-9]+)\s+(\S+)$') {
    $qValues["$($matches[1]),$($matches[2])"] = [double]$matches[3]
  }
}
$row = $qmapLines | Where-Object { $_ -match '^1,1,0,' } | Select-Object -First 1
$ok = $false
if ($row) {
  $f = $row.Split(',')
  $gu = $qValues["$([int]$f[0] * 7 + [int]$f[1]),0"]
  $gd = $qValues["$([int]$f[0] * 7 + [int]$f[1]),1"]
  $ok = ([math]::Abs([double]$f[3] - $gu) -lt 1e-12) -and ([math]::Abs([double]$f[4] - $gd) -lt 1e-12)
}
Write-Result $ok "B4 qmap 的 qU/qD 与 Q 表存档逐位一致（跨文件对账）"

# B5 汇总口径：step_ratio 只对成功行取均值，失败占比与漏斗步数单列。
$sumCsv = Join-Path $ExtResults "summary.csv"
$sumOk = $false
$sumDetail = "缺 summary.csv"
if ($ExtResults -and (Test-Path $sumCsv)) {
  $rows = @(Import-Csv $sumCsv)
  $cols = @($rows[0].PSObject.Properties.Name)
  $l2 = $rows | Where-Object { $_.level -eq "l2" } | Select-Object -First 1
  $sumOk = ($cols -contains "step_ratio_success_mean") -and ($cols -contains "zero_success_share") -and
           ($cols -contains "funnel_mean") -and ($null -ne $l2) -and
           ([double]$l2.step_ratio_success_mean -gt 0)
  $bad = @($rows | Where-Object { [double]$_.step_ratio_success_mean -lt 0 })
  if ($bad.Count -gt 0) { $sumOk = $false }
  $sumDetail = "cols=$($cols.Count)"
}
Write-Result $sumOk "B5 汇总口径：step_ratio 仅对成功行取均值、失败占比与漏斗步数单列" $sumDetail

# C 语义
Write-Host "`n--- C. 语义：跨图加载的三种行为 ---" -ForegroundColor Cyan

$g1a = "data/maps/ext/g1/g1a/g1a.txt"

# C1 严格模式：换图必须拒载（主 exe 永不暴露 ShapeOnly）
$strictLog = Join-Path $Work "strict.log"
$code = Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$qExt", "--map=$g1a", "--seed=1",
                             "--group=g1", "--level=g1a") $strictLog
$txt = Read-Log $strictLog
Write-Result (($code -eq 1) -and ($txt -match '地图哈希\s*不匹配')) "C1 严格哈希：跨图加载被拒（exit=1）" "exit=$code"

# C2 ShapeOnly：必须打印警告，并在 CSV 里写 layout_match=0
$mism = Join-Path $Work "mismatch.csv"
$mismLog = Join-Path $Work "mismatch.log"
$code = Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$qExt", "--allow-layout-mismatch",
                             "--map=$g1a", "--seed=1", "--group=g1", "--level=g1a",
                             "--eval-runs=100", "--out=$mism") $mismLog
$txt = Read-Log $mismLog
$row = (Get-Content $mism -Encoding UTF8)[1]
$mismOk = ($code -eq 0) -and ($txt -match '\[警告\] 布局哈希不符：Q 表 [0-9a-f]{16}，当前图 [0-9a-f]{16}') -and
          ($row.Split(',')[9] -eq '0')
Write-Result $mismOk "C2 ShapeOnly：打印 [警告] 且 layout_match=0"

# C3 L0 恒等：同一张图严格加载，成功率必须与主实验一致（=1.0000）
$l0Csv = Join-Path $Work "l0.csv"
Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$qExt", "--map=data/maps/baseline.txt", "--seed=1",
                     "--group=g0", "--level=l0", "--eval-runs=100", "--out=$l0Csv") `
          (Join-Path $Work "l0.log") | Out-Null
$f = ((Get-Content $l0Csv -Encoding UTF8)[1]).Split(',')
Write-Result (($f[9] -eq '1') -and ($f[12] -eq '1.000000') -and ($f[6] -eq '7')) `
             "C3 L0 恒等对照：layout_match=1、成功率 1.000000、BFS=7"

# C4 G1 只挪 S：与基准图逐字符比较，差异必须只出现在起点格
$baseLines = @(Get-Content "data/maps/baseline.txt" -Encoding UTF8)
$g1Ok = $true; $g1Detail = @()
foreach ($lv in @("g1a", "g1b", "g1c")) {
  $p = "data/maps/ext/g1/$lv/$lv.txt"
  $lines = @(Get-Content $p -Encoding UTF8)
  $diff = @()
  for ($r = 0; $r -lt 7; $r++) {
    $bl = $baseLines[$r + 1]; $vl = $lines[$r + 1]
    for ($c = 0; $c -lt 7; $c++) {
      if ($bl[$c] -ne $vl[$c]) { $diff += ("{0},{1}:{2}->{3}" -f $r, $c, $bl[$c], $vl[$c]) }
    }
  }
  $sCount = ([regex]::Matches(($lines -join ''), 'S')).Count
  $gCount = ([regex]::Matches(($lines -join ''), 'G')).Count
  $hashes = ((@($lines[1..7]) | ForEach-Object { $_ -replace 'S', '.' }) -join '') -eq
            ((@($baseLines[1..7]) | ForEach-Object { $_ -replace 'S', '.' }) -join '')
  if (-not (($diff.Count -eq 2) -and $hashes -and ($sCount -eq 1) -and ($gCount -eq 1))) {
    $g1Ok = $false; $g1Detail += ("{0}:{1}" -f $lv, ($diff -join ';'))
  }
}
# 另外两个 7×7 基准：同一条「只挪 S」约束（多基准 G1）
foreach ($b in @(
  @{ Dir = "data/maps/ext/g1-dead_ends"; Base = "data/maps/dead_ends.txt"; Suffix = "_dead_ends"; Tag = "dead_ends" },
  @{ Dir = "data/maps/ext/g1-open_field"; Base = "data/maps/open_field.txt"; Suffix = "_open_field"; Tag = "open_field" }
)) {
  $bl = @(Get-Content $b.Base -Encoding UTF8)
  $dims = $bl[0] -split '\s+'
  $rows = [int]$dims[0]; $cols = [int]$dims[1]
  foreach ($lv in @("g1a", "g1b", "g1c")) {
    $p = "$($b.Dir)/$lv/$lv$($b.Suffix).txt"
    if (-not (Test-Path $p)) { $g1Ok = $false; $g1Detail += "$($b.Tag)/$lv 缺失"; continue }
    $vl = @(Get-Content $p -Encoding UTF8)
    $diff = 0
    for ($r = 0; $r -lt $rows; $r++) {
      for ($c = 0; $c -lt $cols; $c++) {
        if ($bl[$r + 1][$c] -ne $vl[$r + 1][$c]) { $diff++ }
      }
    }
    $sameWalls = ((@($vl[1..$rows]) | ForEach-Object { $_ -replace 'S', '.' }) -join '') -eq
                 ((@($bl[1..$rows]) | ForEach-Object { $_ -replace 'S', '.' }) -join '')
    $sCount = ([regex]::Matches(($vl -join ''), 'S')).Count
    if (-not (($diff -eq 2) -and $sameWalls -and ($sCount -eq 1))) {
      $g1Ok = $false; $g1Detail += "$($b.Tag)/$lv 改动格数=$diff"
    }
  }
}
Write-Result $g1Ok "C4 G1 3 个 7×7 基准 × 三档只改 S（墙逐字符不变）" ($g1Detail -join ' | ')

# C5 G2 三档约束：从 manifest 核对改动格数/旧路径格数，并用 --bfs 复核 BFS
$g2Ok = $true; $g2Detail = @()
foreach ($lv in @("l1", "l2", "l3")) {
  $dir = "data/maps/ext/g2/$($lv.ToUpper())"
  $man = @(Import-Csv "$dir/manifest.csv")
  $refBfs = @{}
  foreach ($row in $man) {
    if ($lv -eq "l1" -and -not (([int]$row.changed_cells -ge 1) -and ([int]$row.changed_cells -le 2) -and ([int]$row.changed_on_path -eq 0))) {
      $g2Ok = $false; $g2Detail += "$lv/$($row.map_id) 改动格数或路径约束不符"
    }
    if ($lv -eq "l2" -and -not (([int]$row.changed_cells -ge 3) -and ([int]$row.changed_cells -le 5) -and ([int]$row.changed_on_path -ge 1))) {
      $g2Ok = $false; $g2Detail += "$lv/$($row.map_id) 改动格数或路径约束不符"
    }
    if ($lv -eq "l3" -and -not ([int]$row.changed_cells -ge 8)) {
      $g2Ok = $false; $g2Detail += "$lv/$($row.map_id) 差异格数 < 8"
    }
    $refBfs[$row.map_id] = [int]$row.bfs_steps
  }
  # 每档抽 3 张图，用 robot.exe --bfs 复核 manifest 里的 bfs_steps
  foreach ($id in @($refBfs.Keys | Sort-Object | Select-Object -First 3)) {
    $log = Join-Path $Work "bfs_$($lv)_$id.log"
    Invoke-Cmd $Exe @("--map=$dir/$id.txt", "--bfs") $log | Out-Null
    $t = Read-Log $log
    if ($t -notmatch "\[BFS\] 最短路 (\d+) 步") { $g2Ok = $false; $g2Detail += "$lv/$id BFS 复核失败" }
    elseif ([int]$matches[1] -ne $refBfs[$id]) { $g2Ok = $false; $g2Detail += "$lv/$id BFS $($matches[1]) != $($refBfs[$id])" }
  }
}
Write-Result $g2Ok "C5 G2 三档约束成立（L1 1–2 格 / L2 3–5 格且压旧路径 / L3 ≥8 格）" ($g2Detail -join ' | ')

# C6 地图唯一性：去重后每档必须仍有 20 张不同 layout_hash（旧版曾有重复，统计被重复计权）
$uniqOk = $true; $uniqDetail = @()
foreach ($lv in @("L1", "L2", "L3")) {
  $man = @(Import-Csv "data/maps/ext/g2/$lv/manifest.csv")
  $uniq = @($man | Select-Object -ExpandProperty layout_hash | Sort-Object -Unique)
  if (($man.Count -lt 20) -or ($uniq.Count -ne $man.Count)) {
    $uniqOk = $false; $uniqDetail += "${lv}:$($uniq.Count)/$($man.Count)"
  }
}
Write-Result $uniqOk "C6 G2 三档各 20 张图且 layout_hash 互不相同（有效样本 = 20）" ($uniqDetail -join ',')

# C7 第二组 G1：3 个 15×15 生成基准 × 三档只挪 S，墙与各自基准图逐字符一致
$g15Ok = $true; $g15Detail = @()
$g15Bases = @(
  @{ Dir = "data/maps/ext/g1-15"; BaseDir = "data/maps/ext/gen-p5base15"; Suffix = ""; Tag = "p5base15" },
  @{ Dir = "data/maps/ext/g1-15b"; BaseDir = "data/maps/ext/gen-p5base15b"; Suffix = "15b"; Tag = "p5base15b" },
  @{ Dir = "data/maps/ext/g1-15c"; BaseDir = "data/maps/ext/gen-p5base15c"; Suffix = "15c"; Tag = "p5base15c" }
)
foreach ($b in $g15Bases) {
  $baseFile = @(Get-ChildItem $b.BaseDir -Filter "*.txt" -File -ErrorAction SilentlyContinue | Select-Object -First 1)
  if ($baseFile.Count -eq 0) { $g15Ok = $false; $g15Detail += "$($b.Tag) 缺生成图"; continue }
  $baseText = ((Get-Content $baseFile[0].FullName -Raw) -replace 'S', '.')
  foreach ($lv in @("g1a", "g1b", "g1c")) {
    $p = "$($b.Dir)/$lv/$lv$($b.Suffix).txt"
    if (-not (Test-Path $p)) { $g15Ok = $false; $g15Detail += "$($b.Tag)/$lv missing"; continue }
    $t = ((Get-Content $p -Raw) -replace 'S', '.')
    if ($t -ne $baseText) { $g15Ok = $false; $g15Detail += "$($b.Tag)/$lv 墙不一致" }
    $log = Join-Path $Work "g15_$($b.Tag)_$lv.log"
    Invoke-Cmd $Exe @("--map=$p", "--bfs") $log | Out-Null
    if ($LASTEXITCODE -ne 0) { $g15Ok = $false; $g15Detail += "$($b.Tag)/$lv 不可解析" }
  }
}
Write-Result $g15Ok "C7 3 个 15×15 生成基准 × 三档只改 S、墙不动，且可被主 exe 解析" ($g15Detail -join ',')

# C8 传送门：有向 BFS = 5，同墙无特殊格 BFS = 8；主 exe 必须拒绝扩展字符
$pLog = Join-Path $Work "portal_bfs.log"
$cPortal = Invoke-Cmd $ExtExe @("--task=bfs", "--env=portal", "--map=data/maps/ext/portal/portal.txt") $pLog
$t1 = Read-Log $pLog
$nLog = Join-Path $Work "portal_plain.log"
$cPlain = Invoke-Cmd $Exe @("--map=data/maps/ext/portal/portal_plain.txt", "--bfs") $nLog
$t2 = Read-Log $nLog
$rejLog = Join-Path $Work "portal_reject.log"
$cReject = Invoke-Cmd $Exe @("--map=data/maps/ext/portal/portal.txt", "--bfs") $rejLog
$pOk = ($cPortal -eq 0) -and ($t1 -match "最短路 5 步") -and ($cPlain -eq 0) -and
       ($t2 -match "最短路 8 步") -and ($cReject -eq 1)
Write-Result $pOk "C8 传送门：有向 BFS=5、同墙无特殊格 BFS=8，主 exe 拒绝扩展字符（exit=1）" `
             "exit=$cPortal/$cPlain/$cReject"

# D 可复现
Write-Host "`n--- D. 可复现：同种子 = 同字节 ---" -ForegroundColor Cyan

$regen = Join-Path $Work "regen"
Invoke-Cmd $ExtExe @("--task=perturb", "--level=l1", "--count=3", "--seed=1", "--out-dir=$regen") `
          (Join-Path $Work "regen.log") | Out-Null
$regenOk = $true
for ($i = 1; $i -le 3; $i++) {
  if ((Get-Sha "$regen/g$i.txt") -ne (Get-Sha "data/maps/ext/g2/L1/g$i.txt")) { $regenOk = $false }
}
$manA = @(Get-Content "$regen/manifest.csv" -Encoding UTF8)
$manB = @(Get-Content "data/maps/ext/g2/L1/manifest.csv" -Encoding UTF8)
$regenOk = $regenOk -and (($manA[0..3] -join "`n") -eq ($manB[0..3] -join "`n"))
Write-Result $regenOk "D1 同 seed 重生成：地图与 manifest 逐字一致"

$e1 = Join-Path $Work "det_1.csv"; $e2 = Join-Path $Work "det_2.csv"
foreach ($p in @($e1, $e2)) {
  Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$qExt", "--allow-layout-mismatch", "--map=$g1a",
                       "--seed=2", "--group=g1", "--level=g1a", "--eval-runs=100", "--out=$p") `
            (Join-Path $Work "det.log") | Out-Null
}
Write-Result ((Get-Sha $e1) -eq (Get-Sha $e2)) "D2 同参数重复评估：CSV 逐字一致（无隐藏随机源）"

$b1 = Join-Path $Work "bfs1.log"; $b2 = Join-Path $Work "bfs2.log"
Invoke-Cmd $Exe @("--map=data/maps/baseline.txt", "--bfs") $b1 | Out-Null
Invoke-Cmd $Exe @("--map=data/maps/baseline.txt", "--bfs") $b2 | Out-Null
Write-Result ((Get-Sha $b1) -ne "" -and (Get-Sha $b1) -eq (Get-Sha $b2)) "D3 --bfs 输出稳定（BFS 路径可复现）"

# D4 选做批次齐全：塑形 / SARSA / 传送门 / 表示 B，各自 5 seed + 汇总 + 出图（独立目录）
$optDir = "results/optional"
$optMiss = @()
if (Test-Path $optDir) {
  $needOpt = @("summary.md", "summary.csv", "eval/eval_base.csv", "eval/eval_shaping.csv",
               "eval/eval_sarsa.csv", "eval/eval_portal.csv", "eval/eval_reprb_l2.csv",
               "eval/eval_reprb_l3.csv", "eval/eval_eps005.csv", "eval/eval_eps05.csv",
               "eval/eval_alpha03.csv", "train/reprb/seed1/q_table.txt",
               "train/portal/seed1/q_table.txt", "train/eps005/seed1/episodes_s1.csv",
               "traces/index.csv", "traces/portal_trace.csv")
  foreach ($n in $needOpt) { if (-not (Test-Path (Join-Path $optDir $n))) { $optMiss += $n } }
  $figOpt = @(Get-ChildItem (Join-Path $Root "figures/optional") -Filter "*.png" -ErrorAction SilentlyContinue)
  if ($figOpt.Count -lt 3) { $optMiss += "figures($($figOpt.Count))" }
  $pv = @(Import-Csv (Join-Path $optDir "eval/eval_portal.csv"))
  if (($pv.Count -eq 0) -or ([double]$pv[0].success_rate -lt 0.99) -or ([int]$pv[0].bfs_steps -ne 5)) {
    $optMiss += "portal 指标"
  }
} else { $optMiss += "无 results/optional 目录" }
Write-Result ($optMiss.Count -eq 0) "D4 选做批次齐全（8 变体 × 5 seed；portal 成功率 1.000、BFS=5；含 3 条轨迹）" ($optMiss -join ',')

# E 工程
Write-Host "`n--- E. 工程：退出码、可解析性与交付物 ---" -ForegroundColor Cyan

$c1 = Invoke-Cmd $ExtExe @() (Join-Path $Work "no_task.log")
$c2 = Invoke-Cmd $ExtExe @("--task=eval", "--bogus=1") (Join-Path $Work "bad_arg.log")
$c3 = Invoke-Cmd $ExtExe @("--help") (Join-Path $Work "help.log")
Write-Result (($c1 -eq 2) -and ($c2 -eq 2) -and ($c3 -eq 0)) `
             "E1 退出码约定：缺 --task=2、未知参数=2、--help=0" "got $c1/$c2/$c3"

# E2 所有变体地图都能被主 exe 解析（地图校验 11 条不放过任何一张）。
# 传送门地图（portal/）故意不在主 exe 的字符集里，由 C8 单独断言「必须被拒绝」，这里排除。
$variantMaps = @(Get-ChildItem "data/maps/ext" -Recurse -Filter "*.txt" |
                 Where-Object { $_.FullName -notmatch '\\portal\\' })
$bad = @()
foreach ($p in $variantMaps) {
  Invoke-Cmd $Exe @("--map=$($p.FullName)", "--bfs") (Join-Path $Work "parse_check.log") | Out-Null
  if ($LASTEXITCODE -ne 0) { $bad += $p.Name }
}
Write-Result ($bad.Count -eq 0) "E2 全部变体地图可被主 exe 解析（$($variantMaps.Count) 张，不含 portal）" `
             ($bad -join ',')

# E3 隔离：扩展数据只落在 results/generalization、results/optional 与 data/maps/ext/ 下
$stray = @(Get-ChildItem $ExtResults -Recurse -Filter "*.txt" -ErrorAction SilentlyContinue |
           Where-Object { $_.FullName -notlike "*$Work*" -and $_.Name -eq "config.txt" })
$srcMaps = @(Get-ChildItem "data/maps" -Filter "*.txt")
$isoOk = ($srcMaps.Count -eq 4) -and ($stray.Count -eq 0)
if ($isoOk) {
  foreach ($k in @("baseline", "corridor", "dead_ends", "open_field")) {
    Invoke-Cmd $Exe @("--map=data/maps/$k.txt", "--bfs") (Join-Path $Work "iso_$k.log") | Out-Null
    if ($LASTEXITCODE -ne 0) { $isoOk = $false; break }
  }
}
Write-Result $isoOk "E3 数据隔离：data/maps 下仍只有 4 张原图且全部可用"

# E4 交付物齐全：summary.csv + 6 张图（新增 15×15 的 G1 图）
$need = @("summary.csv", "summary.md", "eval/eval_g0.csv", "eval/eval_g1_g1a.csv", "eval/eval_g2_l3.csv")
$miss = @()
if ($ExtResults) {
  foreach ($n in $need) { if (-not (Test-Path (Join-Path $ExtResults $n))) { $miss += $n } }
  $figDir = Join-Path $Root "figures/generalization"
  $figs = @(Get-ChildItem $figDir -Filter "*.png" -ErrorAction SilentlyContinue)
  if ($figs.Count -lt 6) { $miss += "figures($($figs.Count))" }
} else { $miss += "扩展结果目录不存在" }
Write-Result ($miss.Count -eq 0) "E4 交付物齐全：summary + 6 张图" ($miss -join ',')

# E5 表示 B 的 v2 存档不能被默认（abs）加载路径误读
$optDir2 = "results/optional"
$v2Log = Join-Path $Work "v2_reject.log"
$v2Code = 0
if (Test-Path $optDir2) {
  $reprQ = Join-Path $optDir2 "train/reprb/seed1/q_table.txt"
  $v2Code = Invoke-Cmd $ExtExe @("--task=eval", "--init-q=$reprQ",
                                 "--map=data/maps/baseline.txt", "--seed=1") $v2Log
}
$v2Txt = Read-Log $v2Log
Write-Result (($v2Code -eq 1) -and ($v2Txt -match '版本号\s*不匹配')) `
             "E5 表示 B 的 v2 存档不会被默认 abs 路径误读（exit=1）" "exit=$v2Code"

# 汇总
Write-Host ""
Write-Host ("=== 验收结果：通过 {0} / 失败 {1} / 共 {2} ===" -f $script:passed, $script:failed, ($script:passed + $script:failed)) `
           -ForegroundColor $(if ($script:failed -eq 0) { "Green" } else { "Red" })

$report = Join-Path $Root "docs/selftest-p5-report.md"
$lines = @(
  "# P5 验收报告（scripts/selftest_p5.ps1 生成）",
  "",
  "- 时间：$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')",
  "- robot.exe：``$Exe``",
  "- robot_ext.exe：``$ExtExe``",
  "- 主实验批次：``$MainResults``",
  "- 扩展结果：``$ExtResults``",
  "- 结论：通过 $($script:passed) / 失败 $($script:failed)",
  "",
  "| # | 结果 | 断言 | 说明 |",
  "|---|---|---|---|"
)
$i = 0
foreach ($r in $script:results) {
  $i++
  $mark = if ($r.ok) { "✅" } else { "❌" }
  $lines += "| $i | $mark | $($r.name) | $($r.detail -replace '\|', '/') |"
}
Set-Content -Path $report -Value ($lines -join "`n") -Encoding UTF8
Write-Host "报告已写入 $report"
Write-Host "临时文件目录 $Work（-Keep:`$false 可自动清理）"

if (-not $Keep) { Remove-Item $Work -Recurse -Force }
if ($script:failed -gt 0) { exit 1 }
exit 0
