<#
.SYNOPSIS
  P5 扩展实验（G1 多基准 / G2 布局扰动）批量数据采集。

.DESCRIPTION
  数据来源只有一处：robot_ext.exe。
    --task=perturb  生成 G1（g1a/g1b/g1c，支持多基准）与 G2（L1/L2/L3）受控变体地图；
    --task=train    在每张基准图上训练，落盘 Q 表 / qmap / 逐回合 CSV（baseline 额外写 20 列 CSV）；
    --task=eval     载入对应基准图的 Q 表（跨布局），按评估协议（eps=0、不更新 Q、100 回合）评估。

  G1 的「多基准」：
    7×7  ：baseline / dead_ends / open_field（每档 1 张变体 → 3 图 × 5 seed）
    15×15：gen-p5base15 / gen-p5base15b / gen-p5base15c（每档 1 张 → 3 图 × 5 seed）
  这样 G1 的结论不再是「单张图的一次抽样」；map_id 带后缀（如 g1a_dead_ends）保证可区分。

  输出目录（默认 results/ext-gen-<时间戳>）：
    configs/            每个基准 × seed 的生效参数快照
    train*/             Q 表 / qmap / 逐回合 CSV（baseline 的 train/ 额外有 20 列 CSV）
    eval/raw/           一次评估调用一个 CSV
    eval/eval_*.csv     同档多基准合并（表头只留一份）
    maps_manifest/      本轮用到的变体清单（按基准分开命名）
    traces/             诊断轨迹（baseline 的 L0 + 各档最差图）
    run_meta.txt        命令、版本、时间戳

  隔离要求：只写 results/ 与 data/maps/ext/，不碰 data/maps/*.txt。

.PARAMETER Quick
  冒烟模式：train_episodes=50、评估 10 回合、每个 L 档取 2 张图。

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/ext_run.ps1
#>
[Diagnostics.CodeAnalysis.SuppressMessageAttribute('PSAvoidUsingWriteHost', '', Justification = '控制台批处理脚本；彩色进度输出是刻意保留的，且可被 *> 重定向')]
[CmdletBinding()]
param(
  [string] $Exe = "",
  [string] $OutDir = "",
  [int[]]  $Seeds = @(1, 2, 3, 4, 5),
  [int]    $EvalRuns = 100,
  [int]    $TrainEpisodes = 2000,
  [int]    $MapCount = 20,
  [string] $MapSeed = "1",
  [switch] $Quick,
  [switch] $SkipTrain
)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$script:stepFailed = 0

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Root = Split-Path -Parent $ScriptDir
Set-Location $Root

if (-not $Exe) { $Exe = Join-Path $Root "build\robot_ext.exe" }
if (-not (Test-Path $Exe)) {
  Write-Host "[错误] 找不到 $Exe，先运行 build.bat" -ForegroundColor Red
  exit 1
}

if ($Quick) {
  $TrainEpisodes = 50
  $EvalRuns = 10
  $MapCount = 2
}

if (-not $OutDir) {
  $OutDir = Join-Path "results" ("ext-gen-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
}
$OutDir = $OutDir -replace '\\', '/'

$RawDir = "$OutDir/eval/raw"
$CfgDir = "$OutDir/configs"
$ManifestDir = "$OutDir/maps_manifest"
$TrainDirs = @(
  "$OutDir/train", "$OutDir/train-dead", "$OutDir/train-open",
  "$OutDir/train15", "$OutDir/train15b", "$OutDir/train15c"
)
foreach ($d in @($OutDir, $RawDir, $CfgDir, $ManifestDir) + $TrainDirs) {
  New-Item -ItemType Directory -Force -Path $d | Out-Null
}

$G1Levels = @("g1a", "g1b", "g1c")
$G2Levels = @("l1", "l2", "l3")
$G2Dir = @{ "l1" = "L1"; "l2" = "L2"; "l3" = "L3" }

function Invoke-Ext {
  param([string[]] $Arguments, [string] $LogFile)
  & $Exe @Arguments *> $LogFile
  $code = $LASTEXITCODE
  if ($code -ne 0) {
    $script:stepFailed++
    Write-Host ("  [失败] exit={0}  {1}" -f $code, ($Arguments -join ' ')) -ForegroundColor Red
    if (Test-Path $LogFile) { Get-Content $LogFile -Tail 5 | ForEach-Object { "    $_" } }
  }
  return $code
}

function Merge-Csv {
  param([string[]] $Files, [string] $OutFile)
  $writer = $null
  try {
    foreach ($f in $Files) {
      if (-not (Test-Path $f)) { continue }
      $lines = Get-Content -Path $f -Encoding UTF8
      if ($lines.Count -lt 2) { continue }
      if ($null -eq $writer) {
        $writer = New-Object System.IO.StreamWriter($OutFile, $false, (New-Object System.Text.UTF8Encoding($false)))
        $writer.WriteLine($lines[0])
      }
      for ($i = 1; $i -lt $lines.Count; $i++) { $writer.WriteLine($lines[$i]) }
    }
  }
  finally {
    if ($null -ne $writer) { $writer.Close() }
  }
  if (Test-Path $OutFile) {
    $n = (Get-Content -Path $OutFile -Encoding UTF8).Count - 1
    Write-Host ("  [合并] {0}（{1} 行数据）" -f $OutFile, $n)
  }
}
# 基准图与输出布局
$Bases7 = @(
  [pscustomobject]@{ Tag = "base"; Dir = "data/maps/ext/g1"; Suffix = ""; Base = "data/maps/baseline.txt"; Train = "$OutDir/train" },
  [pscustomobject]@{ Tag = "dead"; Dir = "data/maps/ext/g1-dead_ends"; Suffix = "_dead_ends"; Base = "data/maps/dead_ends.txt"; Train = "$OutDir/train-dead" },
  [pscustomobject]@{ Tag = "open"; Dir = "data/maps/ext/g1-open_field"; Suffix = "_open_field"; Base = "data/maps/open_field.txt"; Train = "$OutDir/train-open" }
)

function Resolve-Gen15 {
  param([string] $Tag)
  $files = @(Get-ChildItem "data/maps/ext/$Tag" -Filter "*.txt" -File -ErrorAction SilentlyContinue)
  if ($files.Count -eq 0) {
    Write-Host "[错误] 缺少生成器产物 data/maps/ext/$Tag/*.txt：先运行 mapgen.exe（15x15, rho=0.20, count=1）" -ForegroundColor Red
    exit 1
  }
  return ("data/maps/ext/$Tag/" + $files[0].Name)
}

$Bases15 = @(
  [pscustomobject]@{ Tag = "b1"; Dir = "data/maps/ext/g1-15"; Suffix = ""; Base = (Resolve-Gen15 "gen-p5base15"); Train = "$OutDir/train15" },
  [pscustomobject]@{ Tag = "b2"; Dir = "data/maps/ext/g1-15b"; Suffix = "15b"; Base = (Resolve-Gen15 "gen-p5base15b"); Train = "$OutDir/train15b" },
  [pscustomobject]@{ Tag = "b3"; Dir = "data/maps/ext/g1-15c"; Suffix = "15c"; Base = (Resolve-Gen15 "gen-p5base15c"); Train = "$OutDir/train15c" }
)

# 15×15 的 eval level 固定为 g1a15/g1b15/g1c15（三张基准合并到同一档），map_id 带后缀区分。
function Get-Level15 { param([string] $Lv) return ($Lv + "15") }

Write-Host "=== P5 扩展实验数据采集 ===" -ForegroundColor Cyan
Write-Host "  exe        = $Exe"
Write-Host "  输出       = $OutDir"
Write-Host "  seeds      = $($Seeds -join '/')   train_episodes=$TrainEpisodes   eval_runs=$EvalRuns   maps/level=$MapCount"
Write-Host "  G1 基准 7x7 = $((($Bases7 | ForEach-Object Base) -join ' / '))"
Write-Host "  G1 基准 15x15 = $((($Bases15 | ForEach-Object Base) -join ' / '))"

# 0. 变体地图（缺失则生成；已有则复用，保证可复现）
Write-Host "`n[1/5] 检查变体地图" -ForegroundColor Cyan

foreach ($b in $Bases7) {
  if (-not (Test-Path $b.Base)) {
    Write-Host "[错误] 基准图不存在：$($b.Base)" -ForegroundColor Red
    exit 1
  }
  foreach ($lv in $G1Levels) {
    $id = $lv + $b.Suffix
    $map = "$($b.Dir)/$lv/$id.txt"
    if (Test-Path $map) { continue }
    Write-Host "  生成 $id（基准 $($b.Base)）"
    Invoke-Ext -Arguments @("--task=perturb", "--level=$lv", "--base=$($b.Base)",
                            "--out-dir=$($b.Dir)/$lv", "--g1-id=$id", "--seed=$MapSeed") `
               -LogFile "$OutDir/perturb_$id.log" | Out-Null
  }
}

foreach ($b in $Bases15) {
  if (-not (Test-Path $b.Base)) {
    Write-Host "[错误] 基准图不存在：$($b.Base)" -ForegroundColor Red
    exit 1
  }
  foreach ($lv in $G1Levels) {
    $id = $lv + $b.Suffix
    $map = "$($b.Dir)/$lv/$id.txt"
    if (Test-Path $map) { continue }
    Write-Host "  生成 $id（基准 $($b.Base)）"
    Invoke-Ext -Arguments @("--task=perturb", "--level=$lv", "--base=$($b.Base)",
                            "--out-dir=$($b.Dir)/$lv", "--g1-id=$id", "--seed=$MapSeed") `
               -LogFile "$OutDir/perturb_$id.log" | Out-Null
  }
}

$needG2 = @()
foreach ($lv in $G2Levels) {
  $mf = "data/maps/ext/g2/$($lv.ToUpper())/manifest.csv"
  if (-not (Test-Path $mf)) { $needG2 += $lv; continue }
  # 旧版本没有同批去重，manifest 里可能出现重复 layout_hash；少于 MapCount 个不同图就重生成。
  $uniq = @(Import-Csv $mf | Select-Object -ExpandProperty layout_hash | Sort-Object -Unique)
  if ($uniq.Count -lt $MapCount) { $needG2 += $lv }
}
foreach ($lv in $needG2) {
  Write-Host "  生成 $lv x$MapCount"
  Invoke-Ext -Arguments @("--task=perturb", "--level=$lv", "--count=$MapCount", "--seed=$MapSeed") `
             -LogFile "$OutDir/perturb_$lv.log" | Out-Null
}
if ($script:stepFailed -gt 0) {
  Write-Host "[中止] 地图生成失败，见 $OutDir/perturb_*.log" -ForegroundColor Red
  exit 1
}

foreach ($b in $Bases7) {
  foreach ($lv in $G1Levels) {
    Copy-Item "$($b.Dir)/$lv/manifest.csv" "$ManifestDir/g1_$($b.Tag)_$lv.csv" -Force
  }
}
foreach ($b in $Bases15) {
  foreach ($lv in $G1Levels) {
    Copy-Item "$($b.Dir)/$lv/manifest.csv" "$ManifestDir/g1_15_$($b.Tag)_$lv.csv" -Force
  }
}
foreach ($lv in $G2Levels) {
  Copy-Item "data/maps/ext/g2/$($G2Dir[$lv])/manifest.csv" "$ManifestDir/$lv.csv" -Force
}
# 1. 训练（每个基准 × seed 一份 Q 表）
Write-Host "`n[2/5] 训练：6 个基准 × $($Seeds.Count) seed，$TrainEpisodes 回合" -ForegroundColor Cyan
foreach ($b in @($Bases7 + $Bases15)) {
  foreach ($s in $Seeds) {
    $seedDir = "$($b.Train)/seed$s"
    New-Item -ItemType Directory -Force -Path $seedDir | Out-Null
    $q = "$seedDir/q_table.txt"
    if ($SkipTrain -and (Test-Path $q)) {
      Write-Host "  $($b.Tag) seed=$s 复用已有 Q 表"
      continue
    }
    Write-Host "  $($b.Tag) seed=$s"
    $argv = @(
      "--task=train", "--map=$($b.Base)", "--seed=$s", "--quiet",
      "--set", "train_episodes=$TrainEpisodes",
      "--save-q=$q",
      "--qmap=$seedDir/qmap_s$s.csv",
      "--episodes=$seedDir/episodes_s$s.csv",
      "--out=$CfgDir/$($b.Tag)_s$s.txt"
    )
    if ($b.Tag -eq "base") { $argv += @("--csv=$seedDir/result_s$s.csv") }
    Invoke-Ext -Arguments $argv -LogFile "$seedDir/train.log" | Out-Null
  }
}
if ($script:stepFailed -gt 0) {
  Write-Host "[中止] 训练失败，见 $OutDir/train*/seed*/train.log" -ForegroundColor Red
  exit 1
}
# 2. 评估
Write-Host "`n[3/5] 评估（eps=0、不更新 Q、$EvalRuns 回合）" -ForegroundColor Cyan
foreach ($b in $Bases7) {
  foreach ($s in $Seeds) {
    $q = "$($b.Train)/seed$s/q_table.txt"

    # L0：该基准图 + 严格哈希（同一 MDP 的恒等对照）。
    Invoke-Ext -Arguments @(
      "--task=eval", "--init-q=$q", "--map=$($b.Base)",
      "--seed=$s", "--group=g0", "--level=l0", "--eval-runs=$EvalRuns",
      "--out=$RawDir/l0_$($b.Tag)_s$s.csv"
    ) -LogFile "$RawDir/l0_$($b.Tag)_s$s.log" | Out-Null

    # G1：只挪起点、墙不动 -> 跳过布局哈希（会打印 [警告]）。
    foreach ($lv in $G1Levels) {
      $id = $lv + $b.Suffix
      Invoke-Ext -Arguments @(
        "--task=eval", "--init-q=$q", "--allow-layout-mismatch",
        "--map=$($b.Dir)/$lv/$id.txt",
        "--seed=$s", "--group=g1", "--level=$lv", "--eval-runs=$EvalRuns",
        "--out=$RawDir/g1_${lv}_$($b.Tag)_s$s.csv"
      ) -LogFile "$RawDir/g1_${lv}_$($b.Tag)_s$s.log" | Out-Null
    }
  }
}

foreach ($b in $Bases15) {
  foreach ($s in $Seeds) {
    $q = "$($b.Train)/seed$s/q_table.txt"

    Invoke-Ext -Arguments @(
      "--task=eval", "--init-q=$q", "--map=$($b.Base)",
      "--seed=$s", "--group=g0b", "--level=l0b", "--eval-runs=$EvalRuns",
      "--out=$RawDir/l0b_$($b.Tag)_s$s.csv"
    ) -LogFile "$RawDir/l0b_$($b.Tag)_s$s.log" | Out-Null

    foreach ($lv in $G1Levels) {
      $id = $lv + $b.Suffix
      $level = Get-Level15 $lv
      Invoke-Ext -Arguments @(
        "--task=eval", "--init-q=$q", "--allow-layout-mismatch",
        "--map=$($b.Dir)/$lv/$id.txt",
        "--seed=$s", "--group=g1-15", "--level=$level", "--eval-runs=$EvalRuns",
        "--out=$RawDir/${level}_$($b.Tag)_s$s.csv"
      ) -LogFile "$RawDir/${level}_$($b.Tag)_s$s.log" | Out-Null
    }
  }
}

foreach ($s in $Seeds) {
  $q = "$OutDir/train/seed$s/q_table.txt"
  foreach ($lv in $G2Levels) {
    for ($i = 1; $i -le $MapCount; $i++) {
      $mapFile = "data/maps/ext/g2/$($G2Dir[$lv])/g$i.txt"
      if (-not (Test-Path $mapFile)) { continue }
      Invoke-Ext -Arguments @(
        "--task=eval", "--init-q=$q", "--allow-layout-mismatch",
        "--map=$mapFile",
        "--seed=$s", "--group=g2", "--level=$lv", "--eval-runs=$EvalRuns",
        "--out=$RawDir/g2_${lv}_g${i}_s$s.csv"
      ) -LogFile "$RawDir/g2_${lv}_g${i}_s$s.log" | Out-Null
    }
  }
}

# 3. 合并
Write-Host "`n[4/5] 合并评估结果" -ForegroundColor Cyan
$l0Files = @()
foreach ($b in $Bases7) { foreach ($s in $Seeds) { $l0Files += "$RawDir/l0_$($b.Tag)_s$s.csv" } }
Merge-Csv -Files $l0Files -OutFile "$OutDir/eval/eval_g0.csv"

foreach ($lv in $G1Levels) {
  $files = @()
  foreach ($b in $Bases7) { foreach ($s in $Seeds) { $files += "$RawDir/g1_${lv}_$($b.Tag)_s$s.csv" } }
  Merge-Csv -Files $files -OutFile "$OutDir/eval/eval_g1_$lv.csv"
}

$l0bFiles = @()
foreach ($b in $Bases15) { foreach ($s in $Seeds) { $l0bFiles += "$RawDir/l0b_$($b.Tag)_s$s.csv" } }
Merge-Csv -Files $l0bFiles -OutFile "$OutDir/eval/eval_g0b.csv"

foreach ($lv in $G1Levels) {
  $level = Get-Level15 $lv
  $files = @()
  foreach ($b in $Bases15) { foreach ($s in $Seeds) { $files += "$RawDir/${level}_$($b.Tag)_s$s.csv" } }
  Merge-Csv -Files $files -OutFile "$OutDir/eval/eval_g1b_$level.csv"
}

foreach ($lv in $G2Levels) {
  $files = @()
  foreach ($s in $Seeds) {
    for ($i = 1; $i -le $MapCount; $i++) { $files += "$RawDir/g2_${lv}_g${i}_s$s.csv" }
  }
  Merge-Csv -Files $files -OutFile "$OutDir/eval/eval_g2_$lv.csv"
}
# 3b. 诊断轨迹：每档挑 seed1 成功率最低的那张图，存一条 eps=0 贪心轨迹
Write-Host "`n[4b] 诊断轨迹（seed 1，每档取成功率最低的图）" -ForegroundColor Cyan
$TraceDir = "$OutDir/traces"
New-Item -ItemType Directory -Force -Path $TraceDir | Out-Null
$TraceIndex = New-Object System.Collections.ArrayList

$MapPath7 = @{}
$QPath7 = @{}
foreach ($b in $Bases7) {
  foreach ($lv in $G1Levels) {
    $id = $lv + $b.Suffix
    $MapPath7[$id] = "$($b.Dir)/$lv/$id.txt"
    $QPath7[$id] = "$($b.Train)/seed1/q_table.txt"
  }
}
$MapPath15 = @{}
$QPath15 = @{}
foreach ($b in $Bases15) {
  foreach ($lv in $G1Levels) {
    $id = $lv + $b.Suffix
    $MapPath15[$id] = "$($b.Dir)/$lv/$id.txt"
    $QPath15[$id] = "$($b.Train)/seed1/q_table.txt"
  }
}

$pickList = @(
  @{ Level = "l0";    Csv = "$OutDir/eval/eval_g0.csv";          MapOf = { "data/maps/baseline.txt" }; QOf = { "$OutDir/train/seed1/q_table.txt" } },
  @{ Level = "g1a";   Csv = "$OutDir/eval/eval_g1_g1a.csv";      MapOf = { param($id) $MapPath7[$id] };  QOf = { param($id) $QPath7[$id] } },
  @{ Level = "g1b";   Csv = "$OutDir/eval/eval_g1_g1b.csv";      MapOf = { param($id) $MapPath7[$id] };  QOf = { param($id) $QPath7[$id] } },
  @{ Level = "g1c";   Csv = "$OutDir/eval/eval_g1_g1c.csv";      MapOf = { param($id) $MapPath7[$id] };  QOf = { param($id) $QPath7[$id] } },
  @{ Level = "g1c15"; Csv = "$OutDir/eval/eval_g1b_g1c15.csv";   MapOf = { param($id) $MapPath15[$id] }; QOf = { param($id) $QPath15[$id] } },
  @{ Level = "l2";    Csv = "$OutDir/eval/eval_g2_l2.csv";       MapOf = { param($id) "data/maps/ext/g2/L2/$id.txt" }; QOf = { "$OutDir/train/seed1/q_table.txt" } },
  @{ Level = "l3";    Csv = "$OutDir/eval/eval_g2_l3.csv";       MapOf = { param($id) "data/maps/ext/g2/L3/$id.txt" }; QOf = { "$OutDir/train/seed1/q_table.txt" } }
)

foreach ($pick in $pickList) {
  if (-not (Test-Path $pick.Csv)) { continue }
  $rows = @(Import-Csv $pick.Csv | Where-Object { $_.seed -eq "1" })
  if ($pick.Level -eq "l0") { $rows = @($rows | Where-Object { $_.map_id -eq "baseline" }) }
  if ($rows.Count -eq 0) { continue }
  $worst = $rows | Sort-Object { [double]$_.success_rate }, { $_.map_id } | Select-Object -First 1
  $mapPath = & $pick.MapOf $worst.map_id
  $qPath = & $pick.QOf $worst.map_id
  if ((-not (Test-Path $mapPath)) -or (-not (Test-Path $qPath))) { continue }

  $traceFile = "$TraceDir/$($pick.Level)_$($worst.map_id).csv"
  $targs = @("--task=eval", "--init-q=$qPath", "--map=$mapPath", "--seed=1",
             "--group=trace", "--level=$($pick.Level)", "--eval-runs=1",
             "--out=$TraceDir/$($pick.Level).csv", "--trace=$traceFile")
  if ($pick.Level -ne "l0") { $targs += "--allow-layout-mismatch" }
  $code = Invoke-Ext -Arguments $targs -LogFile "$TraceDir/$($pick.Level).log"
  if ($code -ne 0) { continue }
  [void]$TraceIndex.Add([pscustomobject]@{
    level = $pick.Level; map_id = $worst.map_id; map_path = $mapPath
    success_rate = $worst.success_rate; trace = $traceFile
  })
  Write-Host "  $($pick.Level) -> $($worst.map_id)（成功率 $($worst.success_rate)）"
}
$TraceIndex | Export-Csv -Path "$TraceDir/index.csv" -NoTypeInformation -Encoding UTF8

# 4. 运行元信息
$exeHash = (Get-FileHash $Exe -Algorithm SHA256).Hash
# 源码版本：优先取 git 的 HEAD；不在仓库里就写 unavailable，不猜
$srcCommit = "unavailable"
try {
  $gitOut = & git -C $Root rev-parse HEAD 2>$null
  if ($LASTEXITCODE -eq 0 -and $gitOut) { $srcCommit = "$gitOut".Trim() }
} catch { $srcCommit = "unavailable" }
# 每张基准图的 SHA-256 前 16 位：地图是输入，换一张图结果就不可比，必须留痕
function Get-MapTag { param([string] $Path)
  if (-not (Test-Path $Path)) { return "missing" }
  return ((Get-FileHash $Path -Algorithm SHA256).Hash.Substring(0, 16))
}
$mapTags = @()
foreach ($b in $Bases7)  { $mapTags += ("7x7  " + $b.Base + "  " + (Get-MapTag $b.Base)) }
foreach ($b in $Bases15) { $mapTags += ("15x15 " + $b.Base + "  " + (Get-MapTag $b.Base)) }
$meta = @(
  "# P5 扩展实验运行记录",
  "时间        = $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')",
  "src_commit  = $srcCommit",
  "exe         = $Exe",
  "exe_sha256  = $exeHash",
  "seeds       = $($Seeds -join '/')",
  "train_episodes = $TrainEpisodes",
  "eval_runs   = $EvalRuns",
  "maps/level  = $MapCount  (map_seed=$MapSeed)",
  "g1_bases_7x7 = $((($Bases7 | ForEach-Object Base) -join ' / '))",
  "g1_bases_15  = $((($Bases15 | ForEach-Object Base) -join ' / '))",
  "quick       = $($Quick.IsPresent)",
  "ps_version  = $($PSVersionTable.PSVersion)",
  "",
  "基准图 SHA-256 前 16 位（换一张图结果就不可比，源图是输入的一部分）：",
  ($mapTags | ForEach-Object { "  $_" }),
  "",
  "命令：",
  "  powershell -ExecutionPolicy Bypass -File scripts/ext_run.ps1 -OutDir <目录>",
  "  robot_ext.exe --task=train --map=<base> --seed=<s> --quiet --set train_episodes=$TrainEpisodes ...",
  "  robot_ext.exe --task=eval  --init-q=<q> [--allow-layout-mismatch] --map=<map> --seed=<s> --eval-runs=$EvalRuns ..."
)
Set-Content -Path "$OutDir/run_meta.txt" -Value $meta -Encoding UTF8

Write-Host ""
if ($script:stepFailed -gt 0) {
  Write-Host "[完成但有失败] $($script:stepFailed) 步失败，检查 $OutDir 下 *.log" -ForegroundColor Yellow
  exit 1
}
Write-Host "[完成] 数据在 $OutDir" -ForegroundColor Green
Write-Host "  下一步：python -X utf8 scripts/ext_plots.py --dir $OutDir" -ForegroundColor Green
exit 0




