#Requires -Version 5.1
<#
    selftest_p1.ps1 -- P1 地图 / BFS / 地图生成器自测

    覆盖：
      1) 6 张地图的 BFS 基准（含不可达 -1、起终同点 0）；
      2) 10 个 data/maps/_bad 非法用例 + 1 个文件不存在用例，必须退出码 1；
      3) 菜单 1 的载入地图路径；
      4) mapgen 输出结构、manifest 8 列、每张图可载入、同 seed 逐字复现；
      5) mapgen 的失败路径（约束长期不满足 → 退出码 1）与参数错误（退出码 2）。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\selftest_p1.ps1
    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [string] $Exe = ".\build\robot.exe",
  [string] $MapGenExe = ".\build\mapgen.exe",
  [string] $Config = ".\configs\baseline.txt",
  [string] $WorkDir = ".\results\_selftest_p1"
)

$ErrorActionPreference = 'Continue'
# Windows PowerShell 5.1 默认按 ANSI 解码原生命令输出；robot/mapgen 输出 UTF-8，这里显式对齐。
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

# Windows PowerShell 5.1 用管道喂 stdin 时会带 BOM，导致首行不是整数；
# 这里落到临时文件，用 cmd 的输入重定向喂 stdin（与 docs/reproduce.md 的手测命令一致）。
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
if (-not (Test-Path -LiteralPath $MapGenExe -PathType Leaf)) {
  Write-Host "[ERROR] map generator not found: $MapGenExe (run build.bat first)" -ForegroundColor Red
  exit 1
}

# 1. BFS 基准
# Steps = -1 表示不可达；0 表示起点与终点同格。
$bfsCases = @(
  @{ Map = 'data\maps\baseline.txt';         Steps = 7  },
  @{ Map = 'data\maps\corridor.txt';         Steps = 8  },
  @{ Map = 'data\maps\dead_ends.txt';        Steps = 13 },
  @{ Map = 'data\maps\open_field.txt';       Steps = 4  },
  @{ Map = 'data\maps\_edge\unreachable.txt';   Steps = -1 },
  @{ Map = 'data\maps\_edge\start_is_goal.txt'; Steps = 0  }
)

foreach ($case in $bfsCases) {
  $output = & $Exe "--config=$Config" "--map=$($case.Map)" --bfs 2>&1
  $exitCode = $LASTEXITCODE
  $text = ($output | Out-String)
  $ok = ($exitCode -eq 0)
  if ($case.Steps -lt 0) {
    $ok = $ok -and $text.Contains('终点不可达')
  }
  elseif ($case.Steps -eq 0) {
    $ok = $ok -and $text.Contains('起点与终点同格：0 步')
  }
  else {
    $ok = $ok -and $text.Contains("最短路 $($case.Steps) 步")
  }
  Write-Result $ok "BFS $($case.Map) → $($case.Steps)" "exit=$exitCode"
}

# 2. 非法地图
$badFiles = @(Get-ChildItem -LiteralPath 'data\maps\_bad' -Filter *.txt -File | Sort-Object Name)
foreach ($file in $badFiles) {
  $relative = 'data\maps\_bad\' + $file.Name
  $output = & $Exe "--config=$Config" "--map=$relative" --bfs 2>&1
  $exitCode = $LASTEXITCODE
  $text = ($output | Out-String)
  $ok = ($exitCode -eq 1) -and $text.Contains('地图载入失败')
  Write-Result $ok "bad map $($file.Name)" "exit=$exitCode"
}

$output = & $Exe "--config=$Config" '--map=data\maps\_bad\__does_not_exist__.txt' --bfs 2>&1
$text = ($output | Out-String)
Write-Result (($LASTEXITCODE -eq 1) -and $text.Contains('地图载入失败')) 'bad map 文件不存在' "exit=$LASTEXITCODE"

# 3. 菜单 1
$menuRun = Invoke-WithInput -FilePath $Exe -Arguments "--config=$Config" `
                            -InputText "1`r`n`r`n0`r`n"
$menuOk = ($menuRun.ExitCode -eq 0) -and ($menuRun.Output.Contains('[BFS] 最短路 7 步'))
Write-Result $menuOk '菜单 1 载入地图 + BFS' "exit=$($menuRun.ExitCode)"

# 4. 地图生成器
# 递归删除前先确认 WorkDir 在 results\ 之下，避免 -WorkDir 误传成工程根目录。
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

$genDir = Join-Path $WorkDir 'gen'
$genCount = 6
$genArgs = @(
  '--rows=7', '--cols=7', '--density=0.30', "--count=$genCount", '--seed=100',
  '--min-detour=1.2', '--connect=all', "--out-dir=$genDir"
)

& $MapGenExe @genArgs | Out-Null
$genExit = $LASTEXITCODE
$manifestPath = Join-Path $genDir 'manifest.csv'
$genMaps = @(Get-ChildItem -LiteralPath $genDir -Filter *.txt -File -ErrorAction SilentlyContinue)
$manifest = @()
if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
  $manifest = @(Import-Csv -LiteralPath $manifestPath)
}

$ok = ($genExit -eq 0) -and ($genMaps.Count -eq $genCount) -and ($manifest.Count -eq $genCount)
Write-Result $ok "mapgen 输出 $genCount 张 + manifest" "exit=$genExit maps=$($genMaps.Count) rows=$($manifest.Count)"

$expectedCols = @('map_id', 'rows', 'cols', 'density', 'bfs_steps', 'detour_ratio',
                  'sg_manhattan', 'layout_hash')
$actualCols = @()
if ($manifest.Count -gt 0) {
  $actualCols = @($manifest[0].PSObject.Properties.Name)
}
$columnsOk = ($actualCols.Count -eq $expectedCols.Count)
for ($i = 0; $columnsOk -and $i -lt $expectedCols.Count; ++$i) {
  if ($actualCols[$i] -ne $expectedCols[$i]) { $columnsOk = $false }
}
Write-Result $columnsOk 'mapgen manifest 8 列顺序' ($actualCols -join ',')

foreach ($row in $manifest) {
  $mapRelative = Join-Path $genDir ($row.map_id + '.txt')
  $output = & $Exe "--config=$Config" "--map=$mapRelative" --bfs 2>&1
  $exitCode = $LASTEXITCODE
  $text = ($output | Out-String)
  $ok = ($exitCode -eq 0) -and $text.Contains('[BFS] 最短路') -and ([int]$row.bfs_steps -gt 0)
  Write-Result $ok "生成图可载入 $($row.map_id) (bfs=$($row.bfs_steps))" "exit=$exitCode"
}

$before = Get-Content -LiteralPath $manifestPath -Raw
& $MapGenExe @genArgs | Out-Null
$rerunExit = $LASTEXITCODE
$after = Get-Content -LiteralPath $manifestPath -Raw
Write-Result (($rerunExit -eq 0) -and ($before -ceq $after)) 'mapgen 同 seed 逐字复现' "exit=$rerunExit"

# 约束长期不满足：min-detour=10 在 7x7 上不可能达到 → 退出码 1，且不产出地图文件。
$failDir = Join-Path $WorkDir 'gen-impossible'
& $MapGenExe '--rows=7' '--cols=7' '--count=1' '--seed=9' '--density=0.10' `
             '--min-detour=10' '--max-attempts=3' "--out-dir=$failDir" 2>&1 | Out-Null
$failExit = $LASTEXITCODE
$failMaps = @(Get-ChildItem -LiteralPath $failDir -Filter *.txt -File -ErrorAction SilentlyContinue)
Write-Result (($failExit -eq 1) -and ($failMaps.Count -eq 0)) 'mapgen 不满足约束 → 退出码 1' "exit=$failExit maps=$($failMaps.Count)"

& $MapGenExe '--density=1.5' 2>&1 | Out-Null
Write-Result ($LASTEXITCODE -eq 2) 'mapgen 参数错误 → 退出码 2' "exit=$LASTEXITCODE"

# 汇总
if ($script:failed -eq 0) {
  Write-Host '[done ] 全部通过' -ForegroundColor Green
  exit 0
}
Write-Host "[done ] $($script:failed) failed" -ForegroundColor Red
exit 1
