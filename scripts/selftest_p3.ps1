#Requires -Version 5.1
<#
    selftest_p3.ps1 -- P3 训练循环 + 评估 + CSV + Q 表存档自测

    覆盖：
      1) baseline 2000 回合：训练/评估摘要、评估成功率 100%、步数 = BFS 7；
      2) --batch --out/--csv 产 20 列 CSV（map_id / bfs_steps / path 正确）；
      3) 同 seed 两次 CSV 逐字一致；不同 seed 的 seed 列不同；
      4) Q 表存档：首行版本号、行数 = rows*cols*4 + 5 行头；
      5) 存档 round-trip：--load-q --demo 两次输出逐字一致且成功；
      6) 加载失败：尺寸不匹配 / 哈希不匹配 / 版本号 / 数据行不足 → 退出码 1；
      7) 边界地图：unreachable 成功率 0、start_is_goal 0 步成功，都不崩；
      8) 菜单 2→3→4→5 流程（训练 / 演示 / 保存 / 加载）。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\selftest_p3.ps1
    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [string] $Exe = ".\build\robot.exe",
  [string] $Config = ".\configs\baseline.txt",
  [string] $WorkDir = ".\results\_selftest_p3"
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

# 递归删除前先确认 WorkDir 在 results\ 之下（同 selftest_p1.ps1）。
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

# 1. baseline 2000 回合
$out = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--train' '--seed=1' 2>&1 | Out-String)
$code = $LASTEXITCODE
$ok = ($code -eq 0) -and $out.Contains('[训练] 2000 回合') -and $out.Contains('[评估] 100 回合') -and
      $out.Contains('成功率 100.0%') -and $out.Contains('step_ratio = 1.000') -and
      $out.Contains('最短路 7 步')
Write-Result $ok 'baseline 训练 2000 回合 → 评估 100%、7 步（= BFS）' "exit=$code"

# 2. CSV 20 列
$csv = Join-Path $WorkDir 'result_s1.csv'
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--batch' '--seed=1' "--csv=$csv" *> (Join-Path $WorkDir 'batch_s1.log')
$code = $LASTEXITCODE
$rows = @()
if (Test-Path -LiteralPath $csv) { $rows = @(Import-Csv -LiteralPath $csv) }
$cols = @()
if ($rows.Count -gt 0) { $cols = @($rows[0].PSObject.Properties.Name) }
$csvOk = ($code -eq 0) -and ($rows.Count -eq 1) -and ($cols.Count -eq 20) -and
         ($rows[0].map_id -eq 'baseline') -and ($rows[0].bfs_steps -eq '7') -and
         ($rows[0].episodes -eq '2000') -and ([double]$rows[0].eval_success_rate -eq 1) -and
         ($rows[0].path -match '^[UDLR](;[UDLR])*$')
Write-Result $csvOk 'CSV 20 列 + map_id/bfs_steps/path 正确' "exit=$code cols=$($cols.Count) rows=$($rows.Count)"

# 3. 可复现性（200 回合，两次同 seed）
$a = Join-Path $WorkDir 'rep_a.csv'
$b = Join-Path $WorkDir 'rep_b.csv'
$c = Join-Path $WorkDir 'rep_c.csv'
foreach ($item in @(@{ Path = $a; Seed = 1 }, @{ Path = $b; Seed = 1 }, @{ Path = $c; Seed = 2 })) {
  & $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--batch' ("--seed=" + $item.Seed) `
        '--set' 'train_episodes=200' "--csv=$($item.Path)" *> (Join-Path $WorkDir 'rep.log')
}
$ok = ((Get-Content -LiteralPath $a -Raw) -ceq (Get-Content -LiteralPath $b -Raw))
Write-Result $ok '同 seed 两次 CSV 逐字一致'
$seedC = ''
if (Test-Path -LiteralPath $c) { $seedC = (Import-Csv -LiteralPath $c)[0].seed }
Write-Result ($seedC -eq '2') '不同 seed 的 CSV seed 列正确' "seed=$seedC"

# 4. Q 表存档结构
$q = Join-Path $WorkDir 'qtable.txt'
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--train' '--seed=1' '--set' 'train_episodes=200' `
      "--save-q=$q" *> (Join-Path $WorkDir 'train_save.log')
$code = $LASTEXITCODE
$qLines = @()
if (Test-Path -LiteralPath $q) { $qLines = @(Get-Content -LiteralPath $q) }
$expectedLines = 7 * 7 * 4 + 5
$ok = ($code -eq 0) -and ($qLines.Count -eq $expectedLines) -and ($qLines[0] -eq '#robot-qtable v1') -and
      ($qLines[1] -match '^map 7 7 [0-9a-f]{16}$') -and ($qLines[2] -eq 'actions 4')
Write-Result $ok "Q 表存档结构（$expectedLines 行）" "exit=$code lines=$($qLines.Count)"

# 5. 存档 round-trip
$d1 = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--demo' "--load-q=$q" 2>&1 | Out-String)
$e1 = $LASTEXITCODE
$d2 = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--demo' "--load-q=$q" 2>&1 | Out-String)
$e2 = $LASTEXITCODE
$ok = ($e1 -eq 0) -and ($e2 -eq 0) -and ($d1 -ceq $d2) -and $d1.Contains('结果=成功') -and
      $d1.Contains('r=0.000')
Write-Result $ok '加载后贪心演示：两次逐字一致且成功' "exit=$e1/$e2"

# 6. 加载失败路径
& $Exe "--config=$Config" '--map=data\maps\open_field.txt' '--demo' "--load-q=$q" *> (Join-Path $WorkDir 'err_size.log')
$sizeExit = $LASTEXITCODE
$sizeText = ((Get-Content -LiteralPath (Join-Path $WorkDir 'err_size.log') -Raw) -replace '\s+', '')
Write-Result (($sizeExit -eq 1) -and $sizeText.Contains('尺寸不匹配')) '尺寸不匹配 → 退出码 1' "exit=$sizeExit"

& $Exe "--config=$Config" '--map=data\maps\dead_ends.txt' '--demo' "--load-q=$q" *> (Join-Path $WorkDir 'err_hash.log')
$hashExit = $LASTEXITCODE
$hashText = ((Get-Content -LiteralPath (Join-Path $WorkDir 'err_hash.log') -Raw) -replace '\s+', '')
Write-Result (($hashExit -eq 1) -and $hashText.Contains('哈希不匹配')) '同尺寸不同地图（哈希）→ 退出码 1' "exit=$hashExit"

$badVersion = Join-Path $WorkDir 'bad_version.txt'
$vLines = @($qLines)
$vLines[0] = '#robot-qtable v2'
[System.IO.File]::WriteAllLines($badVersion, $vLines, (New-Object System.Text.UTF8Encoding($false)))
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--demo' "--load-q=$badVersion" *> (Join-Path $WorkDir 'err_ver.log')
$verExit = $LASTEXITCODE
$verText = ((Get-Content -LiteralPath (Join-Path $WorkDir 'err_ver.log') -Raw) -replace '\s+', '')
Write-Result (($verExit -eq 1) -and $verText.Contains('版本号')) '版本号不匹配 → 退出码 1' "exit=$verExit"

$truncated = Join-Path $WorkDir 'truncated.txt'
$shortLines = @($qLines[0..99])
[System.IO.File]::WriteAllLines($truncated, $shortLines, (New-Object System.Text.UTF8Encoding($false)))
& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--demo' "--load-q=$truncated" *> (Join-Path $WorkDir 'err_short.log')
$shortExit = $LASTEXITCODE
$shortText = ((Get-Content -LiteralPath (Join-Path $WorkDir 'err_short.log') -Raw) -replace '\s+', '')
Write-Result (($shortExit -eq 1) -and $shortText.Contains('数据行不足')) '数据行不足 → 退出码 1' "exit=$shortExit"

# 7. 边界地图
$out = (& $Exe "--config=$Config" '--map=data\maps\_edge\unreachable.txt' '--train' '--seed=1' '--set' 'train_episodes=50' 2>&1 | Out-String)
$ok = ($LASTEXITCODE -eq 0) -and $out.Contains('成功率 0.0%') -and $out.Contains('截断 100')
Write-Result $ok 'unreachable：成功率 0、评估全截断、不崩' "exit=$LASTEXITCODE"

$out = (& $Exe "--config=$Config" '--map=data\maps\_edge\start_is_goal.txt' '--train' '--seed=1' '--set' 'train_episodes=50' 2>&1 | Out-String)
$ok = ($LASTEXITCODE -eq 0) -and $out.Contains('[训练] 50 回合：成功 50') -and
      $out.Contains('起点与终点同格：0 步')
Write-Result $ok 'start_is_goal：训练/评估都 0 步成功，不死循环' "exit=$LASTEXITCODE"

# 8. 菜单 2→3→4→5
$menuQ = 'q_table.txt'
$hadMenuQ = Test-Path -LiteralPath $menuQ
$backup = $null
if ($hadMenuQ) { $backup = Get-Content -LiteralPath $menuQ -Raw }
$menu = Invoke-WithInput -FilePath $Exe -Arguments "--config=$Config --set train_episodes=50" `
                         -InputText "2`n`n3`n`n4`n`n5`n`n0`n"
$menuOk = ($menu.ExitCode -eq 0) -and $menu.Output.Contains('[训练] 50 回合') -and
          $menu.Output.Contains('[存档] 已保存到 q_table.txt') -and
          $menu.Output.Contains('[存档] 已加载 q_table.txt')
Write-Result $menuOk '菜单 2→3→4→5 一条链跑通' "exit=$($menu.ExitCode)"
if ($hadMenuQ) {
  Set-Content -LiteralPath $menuQ -Value $backup -NoNewline -Encoding UTF8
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
