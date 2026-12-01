#Requires -Version 5.1
<#
    selftest_p2.ps1 -- P2 单回合演示自测（不训练，固定 seed 断言）

    覆盖：
      1) baseline：20 回合随机演示，stepLimit = 35，每回合步数在 1..35；
      2) 撞墙行位置不变（from == to）且撞墙不结束回合（撞墙步号 < 回合步数）；
      3) open_field：成功回合的最后一步必须落在终点 (3,3)；
      4) _edge/start_is_goal：0 步、成功、stepLimit = 0；
      5) _edge/unreachable：跑满 200 步后截断，成功数 0；
      6) 同 seed 逐字复现、不同 seed 输出不同；
      7) 参数错误 → 退出码 2；地图不存在 → 退出码 1；
      8) 菜单 3 的单回合随机演示。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\selftest_p2.ps1
    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [string] $Exe = ".\build\robot.exe",
  [string] $Config = ".\configs\baseline.txt"
)

$ErrorActionPreference = 'Continue'
# Windows PowerShell 5.1 默认按 ANSI 解码原生命令输出；robot 输出 UTF-8，这里显式对齐。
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

# 与 selftest_p1.ps1 同一套：PowerShell 5.1 用管道喂 stdin 会带 BOM，改用 cmd 输入重定向。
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

function Get-EpisodeBlocks {
  param([string] $Text)
  return @([regex]::Split($Text, '(?=\[回合 )') | Where-Object { $_ -match '^\[回合 ' })
}

if (-not (Test-Path -LiteralPath $Exe -PathType Leaf)) {
  Write-Host "[ERROR] executable not found: $Exe (run build.bat first)" -ForegroundColor Red
  exit 1
}

# 1. baseline：20 个随机回合
$run = & $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--episode=20' '--seed=1' 2>&1
$exitCode = $LASTEXITCODE
$text = ($run | Out-String)
$blocks = Get-EpisodeBlocks $text
Write-Result (($exitCode -eq 0) -and ($blocks.Count -eq 20)) 'baseline 20 回合' "exit=$exitCode blocks=$($blocks.Count)"
Write-Result ($text.Contains('stepLimit=35')) 'baseline stepLimit = min(200, 5x7) = 35' ''

$stepValues = @([regex]::Matches($text, '步数=(\d+)') | ForEach-Object { [int]$_.Groups[1].Value })
$stepsOk = ($stepValues.Count -eq 20)
foreach ($v in $stepValues) {
  if (($v -lt 1) -or ($v -gt 35)) { $stepsOk = $false }
}
Write-Result $stepsOk '每回合步数都在 1..35' ($stepValues -join ',')

$wallLines = @([regex]::Matches($text, '\[\s*\d+\] [UDLR] \((\d+),(\d+)\) -> \((\d+),(\d+)\) 撞墙'))
$wallOk = ($wallLines.Count -gt 0)
foreach ($m in $wallLines) {
  if (($m.Groups[1].Value -ne $m.Groups[3].Value) -or ($m.Groups[2].Value -ne $m.Groups[4].Value)) {
    $wallOk = $false
  }
}
Write-Result $wallOk '撞墙行位置不变（from == to）' "count=$($wallLines.Count)"

# 撞墙那一步不能被判成 done：步号 < 步数说明撞墙后还有动作；
# 步号 == 步数只允许发生在「截断」回合（结束原因是步数耗尽，不是撞墙）。
$wallNotLast = $true
foreach ($block in $blocks) {
  $steps = [int]([regex]::Match($block, '步数=(\d+)').Groups[1].Value)
  $isSuccess = $block -match '结果=成功'
  foreach ($m in [regex]::Matches($block, '\[\s*(\d+)\] [UDLR] \(\d+,\d+\) -> \(\d+,\d+\) 撞墙')) {
    $k = [int]$m.Groups[1].Value
    if ($k -gt $steps) { $wallNotLast = $false }
    if (($k -eq $steps) -and $isSuccess) { $wallNotLast = $false }
  }
}
Write-Result $wallNotLast '撞墙不结束回合（只有步数耗尽能在撞墙后结束）' ''

# 2. 成功回合的终点
$run = & $Exe "--config=$Config" '--map=data\maps\open_field.txt' '--episode=20' '--seed=1' 2>&1
$exitCode = $LASTEXITCODE
$text = ($run | Out-String)
$blocks = Get-EpisodeBlocks $text
$successBlocks = @($blocks | Where-Object { $_ -match '结果=成功' })
$successOk = ($exitCode -eq 0) -and ($successBlocks.Count -gt 0)
foreach ($block in $successBlocks) {
  $coords = [regex]::Matches($block, '-> \((\d+),(\d+)\)')
  if ($coords.Count -eq 0) { $successOk = $false; continue }
  $last = $coords[$coords.Count - 1]
  if (($last.Groups[1].Value -ne '3') -or ($last.Groups[2].Value -ne '3')) { $successOk = $false }
}
Write-Result $successOk '成功回合最后一步落在终点 (3,3)' "success=$($successBlocks.Count)/20"

# 3. 边界地图
$run = & $Exe "--config=$Config" '--map=data\maps\_edge\start_is_goal.txt' '--episode=1' 2>&1
$text = ($run | Out-String)
$ok = ($LASTEXITCODE -eq 0) -and $text.Contains('stepLimit=0') -and $text.Contains('步数=0 结果=成功')
Write-Result $ok 'start_is_goal：0 步成功，stepLimit = 0' "exit=$LASTEXITCODE"

$run = & $Exe "--config=$Config" '--map=data\maps\_edge\unreachable.txt' '--episode=1' 2>&1
$text = ($run | Out-String)
$ok = ($LASTEXITCODE -eq 0) -and $text.Contains('步数=200 结果=截断') -and $text.Contains('成功 0')
Write-Result $ok 'unreachable：跑满 200 步后截断，成功 0' "exit=$LASTEXITCODE"

# 4. 可复现性（同 seed 同序列）
$a = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--episode=3' '--seed=1' 2>&1 | Out-String)
$b = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--episode=3' '--seed=1' 2>&1 | Out-String)
$c = (& $Exe "--config=$Config" '--map=data\maps\baseline.txt' '--episode=3' '--seed=2' 2>&1 | Out-String)
Write-Result ($a -ceq $b) '同 seed 两次输出逐字一致'
Write-Result (-not ($a -ceq $c)) '不同 seed 输出不同'

# 5. 参数与地图错误
& $Exe '--episode=0' > $null 2>&1
$e1 = $LASTEXITCODE
& $Exe '--episode=abc' > $null 2>&1
$e2 = $LASTEXITCODE
& $Exe '--episode' > $null 2>&1
$e3 = $LASTEXITCODE
Write-Result (($e1 -eq 2) -and ($e2 -eq 2) -and ($e3 -eq 2)) '参数错误 → 退出码 2' "0=$e1 abc=$e2 missing=$e3"

& $Exe "--config=$Config" '--map=data\maps\_no_such_map.txt' '--episode=1' > $null 2>&1
Write-Result ($LASTEXITCODE -eq 1) '地图不存在 → 退出码 1' "exit=$LASTEXITCODE"

# 6. 菜单 3
$menuRun = Invoke-WithInput -FilePath $Exe -Arguments "--config=$Config" -InputText "3`n`n0`n"
$menuOk = ($menuRun.ExitCode -eq 0) -and $menuRun.Output.Contains('[回合 1]') -and
          $menuRun.Output.Contains('步数=')
Write-Result $menuOk '菜单 3 单回合演示' "exit=$($menuRun.ExitCode)"

# 汇总
if ($script:failed -eq 0) {
  Write-Host '[done ] 全部通过' -ForegroundColor Green
  exit 0
}
Write-Host "[done ] $($script:failed) failed" -ForegroundColor Red
exit 1
