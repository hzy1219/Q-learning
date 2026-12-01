<#
.SYNOPSIS
  P5 选做实验 + 参数敏感性批量采集：塑形 / SARSA / 传送门 / 表示 B / ε₀ / α。

.DESCRIPTION
  与 ext_run.ps1（必做：G1/G2）分开，产物也独立：results/ext-opt-<时间戳>/。
  所有训练/评估仍只经 robot_ext.exe，主 exe 的参数表与 20 列 CSV 不动。

  变体：
    base     Q-learning + 绝对坐标（同 MDP 对照，与主实验同协议）
    shaping  势函数塑形 Phi(s) = -Phi * 曼哈顿距离，Q-learning（同 MDP，可与 base 同表比）
    sarsa    on-policy SARSA（同 MDP，只动更新式）
    portal   单向门 + 传送门环境（新 MDP，标尺换 bfsExt，不与主结果比）
    reprb    表示 B：相对目标偏移 + 3x3 墙位图（新状态空间，报混叠率）
    eps005   configs/epsilon_0.05.txt（ε 初值 0.05）
    eps05    configs/epsilon_0.5.txt（ε 初值 0.5）
    alpha03  configs/alpha_0.3.txt（α = 0.3）

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/ext_run_optional.ps1
  powershell -ExecutionPolicy Bypass -File scripts/ext_run_optional.ps1 -Quick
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
  [double] $Phi = 1.0,
  [switch] $Quick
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
  $OutDir = Join-Path "results" ("ext-opt-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
}
$OutDir = $OutDir -replace '\\', '/'

$RawDir = "$OutDir/eval/raw"
$TrainRoot = "$OutDir/train"
foreach ($d in @($OutDir, $RawDir, $TrainRoot)) {
  New-Item -ItemType Directory -Force -Path $d | Out-Null
}

$Variants = @("base", "shaping", "sarsa", "portal", "reprb", "eps005", "eps05", "alpha03")
$G2Dir = @{ "l1" = "L1"; "l2" = "L2"; "l3" = "L3" }
$PortalMap = "data/maps/ext/portal/portal.txt"
$PortalPlain = "data/maps/ext/portal/portal_plain.txt"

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
      for ($i = 1; $i -lt $lines.Count; $i++) {
        $writer.WriteLine($lines[$i])
      }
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

Write-Host "=== P5 选做实验数据采集 ===" -ForegroundColor Cyan
Write-Host "  exe      = $Exe"
Write-Host "  输出     = $OutDir"
Write-Host "  seeds    = $($Seeds -join '/')   train_episodes=$TrainEpisodes   eval_runs=$EvalRuns   phi=$Phi"

# 0. 前置检查
Write-Host "`n[1/4] 检查地图" -ForegroundColor Cyan
if (-not (Test-Path $PortalMap)) {
  Write-Host "[错误] 缺少传送门地图 $PortalMap" -ForegroundColor Red
  exit 1
}
if (-not (Test-Path $PortalPlain)) {
  Write-Host "[错误] 缺少对照地图 $PortalPlain（T/> 换成 . 的同墙图）" -ForegroundColor Red
  exit 1
}
New-Item -ItemType Directory -Force -Path "$OutDir/maps" | Out-Null
Copy-Item $PortalMap "$OutDir/maps/portal.txt" -Force
Copy-Item $PortalPlain "$OutDir/maps/portal_plain.txt" -Force
Write-Host "  portal      = $PortalMap"
Write-Host "  portal_plain= $PortalPlain"

# 1. 训练：同一套 seed / 回合数，只改变体参数
Write-Host "`n[2/4] 训练（$($Variants -join ' / ')）" -ForegroundColor Cyan
foreach ($s in $Seeds) {
  foreach ($v in $Variants) {
    $dir = "$TrainRoot/$v/seed$s"
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $q = "$dir/q_table.txt"
    $argv = @(
      "--task=train", "--seed=$s", "--quiet",
      "--set", "train_episodes=$TrainEpisodes",
      "--save-q=$q",
      "--episodes=$dir/episodes_s$s.csv"
    )
    if ($v -eq "shaping") { $argv += @("--phi=$Phi") }
    elseif ($v -eq "sarsa") { $argv += @("--algo=sarsa") }
    elseif ($v -eq "portal") { $argv += @("--env=portal", "--map=$PortalMap") }
    elseif ($v -eq "reprb") { $argv += @("--repr=relpat") }
    elseif ($v -eq "eps005") { $argv += @("--config=configs/epsilon_0.05.txt", "--map=data/maps/baseline.txt") }
    elseif ($v -eq "eps05") { $argv += @("--config=configs/epsilon_0.5.txt", "--map=data/maps/baseline.txt") }
    elseif ($v -eq "alpha03") { $argv += @("--config=configs/alpha_0.3.txt", "--map=data/maps/baseline.txt") }

    Write-Host "  $v seed=$s"
    Invoke-Ext -Arguments $argv -LogFile "$dir/train.log" | Out-Null
  }
}
if ($script:stepFailed -gt 0) {
  Write-Host "[中止] 训练失败，见 $TrainRoot/*/seed*/train.log" -ForegroundColor Red
  exit 1
}

# 2. 评估
Write-Host "`n[3/4] 评估（eps=0、不更新 Q、$EvalRuns 回合）" -ForegroundColor Cyan
foreach ($s in $Seeds) {
  foreach ($v in @("base", "shaping", "sarsa", "eps005", "eps05", "alpha03")) {
    Invoke-Ext -Arguments @(
      "--task=eval", "--init-q=$TrainRoot/$v/seed$s/q_table.txt", "--map=data/maps/baseline.txt",
      "--seed=$s", "--group=$v", "--level=${v}_l0", "--eval-runs=$EvalRuns",
      "--out=$RawDir/${v}_l0_s$s.csv"
    ) -LogFile "$RawDir/${v}_l0_s$s.log" | Out-Null
  }

  Invoke-Ext -Arguments @(
    "--task=eval", "--repr=relpat", "--init-q=$TrainRoot/reprb/seed$s/q_table.txt",
    "--map=data/maps/baseline.txt", "--seed=$s", "--group=reprb", "--level=reprb_l0",
    "--eval-runs=$EvalRuns", "--out=$RawDir/reprb_l0_s$s.csv"
  ) -LogFile "$RawDir/reprb_l0_s$s.log" | Out-Null

  Invoke-Ext -Arguments @(
    "--task=eval", "--env=portal", "--init-q=$TrainRoot/portal/seed$s/q_table.txt",
    "--map=$PortalMap", "--seed=$s", "--group=portal", "--level=portal",
    "--eval-runs=$EvalRuns", "--out=$RawDir/portal_s$s.csv"
  ) -LogFile "$RawDir/portal_s$s.log" | Out-Null

  foreach ($lv in @("l2", "l3")) {
    for ($i = 1; $i -le $MapCount; $i++) {
      $mapFile = "data/maps/ext/g2/$($G2Dir[$lv])/g$i.txt"
      if (-not (Test-Path $mapFile)) { continue }
      foreach ($v in @("base", "reprb")) {
        $argv = @(
          "--task=eval", "--init-q=$TrainRoot/$v/seed$s/q_table.txt",
          "--allow-layout-mismatch", "--map=$mapFile",
          "--seed=$s", "--group=$v", "--level=${v}_$lv", "--eval-runs=$EvalRuns",
          "--out=$RawDir/${v}_${lv}_g${i}_s$s.csv"
        )
        if ($v -eq "reprb") { $argv += @("--repr=relpat") }
        Invoke-Ext -Arguments $argv -LogFile "$RawDir/${v}_${lv}_g${i}_s$s.log" | Out-Null
      }
    }
  }
}
if ($script:stepFailed -gt 0) {
  Write-Host "[中止] 评估失败，见 $RawDir/*.log" -ForegroundColor Red
  exit 1
}

# 3. 合并
Write-Host "`n[4/4] 合并评估结果" -ForegroundColor Cyan
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/base_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_base.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/shaping_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_shaping.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/sarsa_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_sarsa.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/eps005_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_eps005.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/eps05_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_eps05.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/alpha03_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_alpha03.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/portal_s$_.csv" }) -OutFile "$OutDir/eval/eval_portal.csv"
Merge-Csv -Files @($Seeds | ForEach-Object { "$RawDir/reprb_l0_s$_.csv" }) -OutFile "$OutDir/eval/eval_reprb_l0.csv"
foreach ($lv in @("l2", "l3")) {
  foreach ($v in @("base", "reprb")) {
    $files = @()
    foreach ($s in $Seeds) {
      for ($i = 1; $i -le $MapCount; $i++) { $files += "$RawDir/${v}_${lv}_g${i}_s$s.csv" }
    }
    Merge-Csv -Files $files -OutFile "$OutDir/eval/eval_${v}_$lv.csv"
  }
}

# 3b. 诊断轨迹（portal / base L3 最差图 / 表示 B 的 L3 最差图）
Write-Host "`n[4b] 诊断轨迹" -ForegroundColor Cyan
$TraceDir = "$OutDir/traces"
New-Item -ItemType Directory -Force -Path $TraceDir | Out-Null
$TraceIndex = New-Object System.Collections.ArrayList

# portal：seed1 的 Q 表 + 单回合 eps=0。
Invoke-Ext -Arguments @(
  "--task=eval", "--env=portal", "--init-q=$TrainRoot/portal/seed1/q_table.txt",
  "--map=$PortalMap", "--seed=1", "--group=trace", "--level=portal", "--eval-runs=1",
  "--out=$TraceDir/portal.csv", "--trace=$TraceDir/portal_trace.csv"
) -LogFile "$TraceDir/portal.log" | Out-Null

# 表示对照：L3 上 seed1 成功率最低的那张图，分别用 A（base）与 B（reprb）的 Q 表跑同一条贪心回合。
foreach ($v in @("base", "reprb")) {
  $csv = "$OutDir/eval/eval_${v}_l3.csv"
  if (-not (Test-Path $csv)) { continue }
  $rows = @(Import-Csv $csv | Where-Object { $_.seed -eq "1" })
  if ($rows.Count -eq 0) { continue }
  $worst = $rows | Sort-Object { [double]$_.success_rate }, { $_.map_id } | Select-Object -First 1
  $mapPath = "data/maps/ext/g2/L3/$($worst.map_id).txt"
  if (-not (Test-Path $mapPath)) { continue }
  $targs = @(
    "--task=eval", "--init-q=$TrainRoot/$v/seed1/q_table.txt", "--allow-layout-mismatch",
    "--map=$mapPath", "--seed=1", "--group=trace", "--level=${v}_l3", "--eval-runs=1",
    "--out=$TraceDir/${v}_l3.csv", "--trace=$TraceDir/${v}_l3_$($worst.map_id).csv"
  )
  if ($v -eq "reprb") { $targs += @("--repr=relpat") }
  Invoke-Ext -Arguments $targs -LogFile "$TraceDir/${v}_l3.log" | Out-Null
  [void]$TraceIndex.Add([pscustomobject]@{
    level = "${v}_l3"; map_id = $worst.map_id; map_path = $mapPath
    success_rate = $worst.success_rate; trace = "$TraceDir/${v}_l3_$($worst.map_id).csv"
  })
}

[void]$TraceIndex.Add([pscustomobject]@{
  level = "portal"; map_id = "portal"; map_path = $PortalMap
  success_rate = "1.000000"; trace = "$TraceDir/portal_trace.csv"
})
$TraceIndex | Export-Csv -Path "$TraceDir/index.csv" -NoTypeInformation -Encoding UTF8

$exeHash = (Get-FileHash $Exe -Algorithm SHA256).Hash
$meta = @(
  "# P5 选做实验运行记录",
  "时间        = $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')",
  "exe         = $Exe",
  "exe_sha256  = $exeHash",
  "seeds       = $($Seeds -join '/')",
  "train_episodes = $TrainEpisodes",
  "eval_runs   = $EvalRuns",
  "maps/level  = $MapCount",
  "phi         = $Phi",
  "quick       = $($Quick.IsPresent)",
  "ps_version  = $($PSVersionTable.PSVersion)",
  "",
  "变体：base / shaping / sarsa / portal / reprb / eps005 / eps05 / alpha03",
  "命令：robot_ext.exe --task=train [--phi=<w>|--algo=sarsa|--env=portal|--repr=relpat] ...",
  "      robot_ext.exe --task=eval  --init-q=... [--env=portal|--repr=relpat] [--allow-layout-mismatch] ..."
)
Set-Content -Path "$OutDir/run_meta.txt" -Value $meta -Encoding UTF8

Write-Host ""
if ($script:stepFailed -gt 0) {
  Write-Host "[完成但有失败] $($script:stepFailed) 步失败，检查 $OutDir 下 *.log" -ForegroundColor Yellow
  exit 1
}
Write-Host "[完成] 数据在 $OutDir" -ForegroundColor Green
Write-Host "  下一步：python -X utf8 scripts/ext_plots_optional.py --dir $OutDir" -ForegroundColor Green
exit 0
