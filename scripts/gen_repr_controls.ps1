#Requires -Version 5.1
<#
    gen_repr_controls.ps1 —— 一次生成表示 B 的全部对照原始记录

    产出（全部写进 -OutDir，不借用旧文件）：
      zero_eval/{A,B}_{L2,L3}_g{1..20}_s{1..5}.csv   400 份全零表评估
      conflict/{L2,L3}_g{1..20}.csv                   40 份跨图键冲突明细

    两份零表在 -TablesDir 下（默认 results/optional/repr_controls/tables）：
      zero_abs.txt    v1 绝对坐标存档，供 --init-q 以默认 repr=abs 读
      zero_relpat.txt v2 相对偏移存档，供 --repr=relpat 读
    两份表的所有 Q 值都是 0，评估时贪心在等值动作间随机，因此 A/B 两组成功率
    应当相同——这是"评估流程不依赖具体表"的合法性检查，不是两种表示的优劣比较。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\gen_repr_controls.ps1 `
            -Exe build\robot_ext.exe -OutDir results\optional\repr_controls_new
    生成完后再跑汇总（会先校验 400+40 份齐全）：
        python -X utf8 scripts\repr_controls.py --ctrl results\optional\repr_controls_new

    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [string] $Exe = "build\robot_ext.exe",
  [string] $OutDir = "results\optional\repr_controls_new",
  [string] $TablesDir = "results\optional\repr_controls\tables",
  [string] $Base = "data/maps/baseline.txt",
  [int]    $EvalRuns = 100,
  [int[]]  $Seeds = @(1, 2, 3, 4, 5),
  [int]    $MapCount = 20
)

$ErrorActionPreference = 'Stop'
try { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8 } catch { }

$root = (Get-Location).Path
function Resolve-Path2([string] $p) {
  if ([System.IO.Path]::IsPathRooted($p)) { return [System.IO.Path]::GetFullPath($p) }
  return [System.IO.Path]::GetFullPath((Join-Path $root $p))
}

$exeAbs = Resolve-Path2 $Exe
if (-not (Test-Path -LiteralPath $exeAbs -PathType Leaf)) {
  Write-Host "[错误] 找不到 $exeAbs，先构建 robot_ext.exe" -ForegroundColor Red
  exit 1
}

$absTable = Resolve-Path2 (Join-Path $TablesDir 'zero_abs.txt')
$relTable = Resolve-Path2 (Join-Path $TablesDir 'zero_relpat.txt')
foreach ($t in @($absTable, $relTable)) {
  if (-not (Test-Path -LiteralPath $t -PathType Leaf)) {
    Write-Host "[错误] 缺少全零表 $t" -ForegroundColor Red
    exit 1
  }
}
# 传给被测程序的是相对路径（不是上面两个绝对路径）：CSV 的 init_q 列会原样
# 记下这个字符串，用相对路径归档才能跨机器复现，不会把本机临时目录写进记录。
$absTableArg = ($TablesDir + '/zero_abs.txt') -replace '\\', '/'
$relTableArg = ($TablesDir + '/zero_relpat.txt') -replace '\\', '/'

# 输出目录必须是**空的或不存在**：只有这样才能保证「400+40 份全部由本脚本生成」，
# 不会拿旧文件把缺项蒙混过去。脚本不删除已有内容。
if (Test-Path -LiteralPath $OutDir) {
  $existing = @(Get-ChildItem -LiteralPath $OutDir -Recurse -File -ErrorAction SilentlyContinue)
  if ($existing.Count -gt 0) {
    Write-Host "[错误] 输出目录非空：$OutDir" -ForegroundColor Red
    Write-Host "       请换一个新目录，或先自行清理；本脚本不删除已有内容。" -ForegroundColor Red
    exit 1
  }
}
$zeroDir = Join-Path $OutDir 'zero_eval'
$confDir = Join-Path $OutDir 'conflict'
$logDir = Join-Path $OutDir 'logs'
New-Item -ItemType Directory -Force -Path $zeroDir, $confDir, $logDir | Out-Null


$failed = 0
function Invoke-Gen {
  param([string[]] $Arguments, [string] $LogPath)
  & $exeAbs @Arguments *> $LogPath
  if ($LASTEXITCODE -ne 0) {
    $script:failed++
    Write-Host ("  [失败] exit={0} {1}" -f $LASTEXITCODE, ($Arguments -join ' ')) -ForegroundColor Red
    if (Test-Path -LiteralPath $LogPath) { Get-Content -LiteralPath $LogPath -Tail 3 }
  }
  return $LASTEXITCODE
}

Write-Host '=== 生成表示 B 的对照原始记录 ===' -ForegroundColor Cyan
Write-Host "  exe    = $exeAbs"
Write-Host "  out    = $OutDir"
Write-Host "  zero   = 2 表示 × 2 档 × $MapCount 图 × $($Seeds.Count) seed × $EvalRuns 次评估"
Write-Host "  conflict = 2 档 × $MapCount 图"

foreach ($rep in @('A', 'B')) {
  $table = if ($rep -eq 'A') { $absTableArg } else { $relTableArg }
  $reprArg = if ($rep -eq 'A') { @() } else { @('--repr=relpat') }
  foreach ($level in @('L2', 'L3')) {
    $mapDir = "data/maps/ext/g2/$level"
    for ($g = 1; $g -le $MapCount; $g++) {
      $mapPath = "$mapDir/g$g.txt"
      if (-not (Test-Path -LiteralPath $mapPath)) {
        Write-Host "[错误] 缺少地图 $mapPath（先用 robot_ext --task=perturb 生成）" -ForegroundColor Red
        exit 1
      }
      foreach ($s in $Seeds) {
        $out = Join-Path $zeroDir ("{0}_{1}_g{2}_s{3}.csv" -f $rep, $level, $g, $s)
        $argv = @(
          '--task=eval', "--init-q=$table", "--allow-layout-mismatch",
          "--map=$mapPath", "--seed=$s",
          "--group=zero$rep", "--level=zero${rep}_$level",
          "--eval-runs=$EvalRuns", "--out=$out"
        ) + $reprArg
        Invoke-Gen -Arguments $argv -LogPath (Join-Path $logDir ("zero_{0}_{1}_g{2}_s{3}.log" -f $rep, $level, $g, $s)) | Out-Null
      }
    }
    Write-Host "  全零表 $rep/$level 完成"
  }
}

foreach ($level in @('L2', 'L3')) {
  for ($g = 1; $g -le $MapCount; $g++) {
    $mapPath = "data/maps/ext/g2/$level/g$g.txt"
    $out = Join-Path $confDir ("{0}_g{1}.csv" -f $level, $g)
    Invoke-Gen -Arguments @('--task=repr-conflict', "--base=$Base", "--map=$mapPath",
                            "--out=$out") -LogPath (Join-Path $logDir ("conflict_{0}_g{1}.log" -f $level, $g)) | Out-Null
  }
  Write-Host "  跨图冲突 $level 完成"
}

$zeroCount = @(Get-ChildItem -LiteralPath $zeroDir -Filter '*.csv' -File).Count
$confCount = @(Get-ChildItem -LiteralPath $confDir -Filter '*.csv' -File).Count
Write-Host ''
Write-Host ("零表评估 {0} 份，冲突明细 {1} 份" -f $zeroCount, $confCount)

$expectZero = 2 * 2 * $MapCount * $Seeds.Count
if ($failed -gt 0 -or $zeroCount -ne $expectZero -or $confCount -ne 2 * $MapCount) {
  Write-Host ("[失败] 期望 {0}/{1} 份，实际 {2}/{3} 份，失败步 {4}" -f `
    $expectZero, (2 * $MapCount), $zeroCount, $confCount, $failed) -ForegroundColor Red
  exit 1
}
Write-Host '[完成] 全部生成成功' -ForegroundColor Green
Write-Host "  下一步：python -X utf8 scripts\repr_controls.py --ctrl $OutDir" -ForegroundColor Green
exit 0
