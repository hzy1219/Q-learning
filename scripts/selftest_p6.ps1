#Requires -Version 5.1
<#
    selftest_p6.ps1 —— 第六轮评审修复的自测

    为什么单独建脚本：P1–P5 已被评审认作基线，任何改动都可能让它们从
    「验证修复」变成「验证被改过的脚本」。这里只加新用例，不碰旧脚本。

    覆盖（共 43 条断言）：
      F01（7 条） 训练记录解析：矛盾记录 success&&truncated、未闭合/错位引号、
                  epsilon 越界、td_mean 为负、尾部垃圾 必须被拒；且一行坏数据
                  不得留下半截记录（加载整体失败、按 9 无记录可写、原文件不动）。
      F02（5 条） 显式坏配置 → 非零；显式不存在 → 非零；隐式缺失 → 0 且提示；
                  隐式存在但坏 → 非零；正常路径 → 0。
      T01（3 条） 参数快照往返：alpha=0.123456789012345 写出可被原样读回，
                  二次快照与首次逐字节相同，干净值仍是短写法（0.1 不是 0.1000…1）。
      X01（5 条） SARSA 撞墙自环按标准 TD 更新：手算 alpha=1/gamma=0.9/eps=1/
                  单步上限 1/seed 1 时选撞墙动作，Q(s,撞墙)=-1、td_mean=1、
                  逐回合仅 1 次更新；同参数的 Q-learning 仍过滤撞墙（Q 表无非零项），
                  证明纯 Q-learning 数值路径未被推翻。
      X02（5 条） --task=repr-conflict 冒烟：同图自比为 0 冲突；同尺寸改墙图
                  确有后继冲突；单图冲突率恒 0 附近（这正是不能支持跨图结论的原因）。
      P0（7 条）  -WorkDir 删除边界：结果根目录本身、同前缀兄弟目录（results_backup）、
                  用 .. 逃出 results、绕一圈回到 results、既有的正式结果子目录，
                  全部必须在任何删除动作之前非零退出；带测试标记的专属目录仍放行。
      P1（8 条）  训练来源元数据：非默认 epsilon/下限/步数上限与含空格路径写进 meta
                  且读回不被默认值代填；unknown 往返仍是 unknown；坏 meta（非法数字、
                  非十六进制 hash）不被当成可信来源；sidecar 带 csv_sha256，重启后
                  校验通过，同名 CSV 被换后判错配，unknown 保存时原子改写为 source=unknown。
      A01（1 条） 近似并列候选集合：两个近似相等动作都能被选中，交换枚举顺序亦然；
                  明显不等的仍取大值（不强求恰好各占一半）。
      P2（2 条）  奖励尺度上限：1e308 在训练前被拒；正常尺度不受影响、回报有限。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\selftest_p6.ps1 `
            -Exe C:\path\to\robot.exe -ExtExe C:\path\to\robot_ext.exe
    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [string] $Exe = ".\build\robot.exe",
  [string] $ExtExe = ".\build\robot_ext.exe",
  [string] $Config = ".\configs\baseline.txt",
  [string] $WorkDir = ".\results\_selftest_p6",
  [switch] $Keep = $true
)

$ErrorActionPreference = 'Continue'
# 子进程输出是 UTF-8（robot 启动时把控制台输出代码页设为 65001）；
# Windows PowerShell 5.1 默认按 ANSI 解码，这里显式对齐，否则中文断言全挂。
try {
  [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
}
catch {
}

$script:failed = 0
$script:passed = 0

function Write-Result {
  param([bool] $Ok, [string] $Name, [string] $Detail = '')
  if ($Ok) {
    Write-Host "[PASS] $Name" -ForegroundColor Green
    $script:passed++
  }
  else {
    Write-Host "[FAIL] $Name  $Detail" -ForegroundColor Red
    $script:failed++
  }
}

function Get-Sha {
  param([string] $Path)
  if (Test-Path -LiteralPath $Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
  }
  return ''
}

# 只取「[存档] 已加载 …」之后的来源描述：前面的 [配置] 行会打印当前生效参数
# （含默认 alpha=0.1 / episodes=2000），拿它做断言会把"当前参数"误当成"存档历史"。
function Get-SourceBlock {
  param([string] $Output)
  $idx = $Output.IndexOf('[存档] 已加载')
  if ($idx -lt 0) { return '' }
  $tail = $Output.Substring($idx)
  $next = $tail.IndexOf('[回合')
  if ($next -ge 0) { $tail = $tail.Substring(0, $next) }
  return $tail
}

# 直接跑（非交互）：返回 @{ ExitCode; Output }。Output 已把 CRLF 折掉，
# 便于用 Contains 匹配跨行的中文提示。
function Invoke-Tool {
  param([string] $FilePath, [string[]] $ArgList, [string] $LogPath, [string] $InDir = '')
  $pushed = $false
  if ($InDir) {
    Push-Location -LiteralPath $InDir
    $pushed = $true
  }
  try {
    & $FilePath @ArgList *> $LogPath
    $code = $LASTEXITCODE
  }
  finally {
    if ($pushed) { Pop-Location }
  }
  $text = ''
  if (Test-Path -LiteralPath $LogPath) {
    $text = (Get-Content -LiteralPath $LogPath -Raw) -replace "\r?\n", ''
  }
  return @{ ExitCode = $code; Output = $text }
}

# 交互跑：用 cmd 重定向喂 stdin（robot 的菜单读的是真实 stdin）。
# 不能用上面那种 & + 管道，PowerShell 的管道会给它一个非控制台句柄，
# pauseConsole 会立刻吃掉下一行，回放顺序就乱了。
function Invoke-WithInput {
  param([string] $FilePath, [string] $Arguments, [string] $InputText, [string] $InDir = '')
  $stdinFile = [System.IO.Path]::GetTempFileName()
  $stdoutFile = [System.IO.Path]::GetTempFileName()
  try {
    [System.IO.File]::WriteAllText($stdinFile, $InputText, [System.Text.UTF8Encoding]::new($false))
    $commandLine = '"' + $FilePath + '" ' + $Arguments +
                   ' < "' + $stdinFile + '" > "' + $stdoutFile + '" 2>&1'
    $cd = ''
    if ($InDir) { $cd = 'cd /d "' + $InDir + '" && ' }
    & cmd.exe /c ($cd + $commandLine) | Out-Null
    $exitCode = $LASTEXITCODE
    $output = [System.IO.File]::ReadAllText($stdoutFile, [System.Text.UTF8Encoding]::new($false))
    return @{ ExitCode = $exitCode; Output = ($output -replace "\r?\n", '') }
  }
  finally {
    Remove-Item -LiteralPath $stdinFile, $stdoutFile -Force -ErrorAction SilentlyContinue
  }
}

function Write-Utf8File {
  param([string] $Path, [string] $Text)
  # 显式 LF + 无 BOM：地图/CSV 夹具必须逐字节可预测，不能让 PowerShell 的
  # 默认 Set-Content 写 CRLF。
  $text = $Text -replace "\r\n", "`n"
  [System.IO.File]::WriteAllText($Path, $text, [System.Text.UTF8Encoding]::new($false))
}

Write-Host ''
Write-Host '===== selftest_p6：第六轮评审修复自测 =====' -ForegroundColor Cyan

foreach ($pair in @(@('robot.exe', $Exe), @('robot_ext.exe', $ExtExe))) {
  if (-not (Test-Path -LiteralPath $pair[1] -PathType Leaf)) {
    Write-Host "[ERROR] 找不到 $($pair[0])：$($pair[1])" -ForegroundColor Red
    exit 1
  }
}
if (-not (Test-Path -LiteralPath $Config -PathType Leaf)) {
  Write-Host "[ERROR] 找不到配置文件：$Config" -ForegroundColor Red
  exit 1
}

# 所有产物必须在 results\ 下：任务书明令不许往 data/ 写东西，也不该在工程根
# 留下测试残渣（菜单模式会在 cwd 里写 q_table.txt / episodes.csv）。
#
# 但「位于 results 之下」不能用裸 StartsWith 判断：它会把兄弟目录
# results_backup 也放行（字符串前缀相同、实际不在 results 里），
# 而 results 根目录本身一旦放行，脚本收尾就会把整个正式结果目录递归删掉。
# 因此三条都必须成立才继续：
#   1. 规范化后必须以 results\ 加分隔符开头（不是裸前缀）；
#   2. 不能等于 results 根目录；
#   3. 叶子目录名必须带本脚本的测试标记（只清理它自己创建的那一类目录）。
#
# 判定写成函数，是为了让 P0-01 的负面用例（results 根 / results_backup /
# results\..\data）能在下面被逐个断言，而不是只在启动时跑一次。
function Test-P6WorkDir {
  param(
    [Parameter(Mandatory = $true)][string] $Root,
    [Parameter(Mandatory = $true)][string] $Candidate
  )
  $sep = [System.IO.Path]::DirectorySeparatorChar
  $resRoot = [System.IO.Path]::GetFullPath((Join-Path $Root 'results')).TrimEnd($sep)
  $full = [System.IO.Path]::GetFullPath((Join-Path $Root $Candidate))
  $trimmed = $full.TrimEnd($sep)
  $prefix = $resRoot + $sep

  if (-not $trimmed.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    return @{ Ok = $false; Reason = '-WorkDir 不在 results\ 的真实子目录中'; Path = $full }
  }
  if ($trimmed.Equals($resRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
    return @{ Ok = $false; Reason = '-WorkDir 不能是 results 根目录本身'; Path = $full }
  }
  $leaf = Split-Path -Leaf $trimmed
  if ($leaf -notmatch '^_selftest_p6') {
    return @{
      Ok = $false
      Reason = "-WorkDir 的叶子目录必须以 _selftest_p6 开头（收到 '$leaf'）"
      Path = $full
    }
  }
  return @{ Ok = $true; Reason = ''; Path = $full }
}

$root = (Get-Location).Path
$guard = Test-P6WorkDir -Root $root -Candidate $WorkDir
if (-not $guard.Ok) {
  Write-Host "[ERROR] $($guard.Reason)；收到 $($guard.Path)" -ForegroundColor Red
  Write-Host "        未执行任何删除。" -ForegroundColor Red
  exit 1
}

# 每次运行使用唯一子目录：即使上次异常退出留下半个夹具，也不会复用旧内容，
# 更不会误删别人的目录。
$fullWork = Join-Path $guard.Path ("run-" + (Get-Date -Format 'yyyyMMdd-HHmmss'))
if (Test-Path -LiteralPath $fullWork) {
  Write-Host "[ERROR] 本次唯一测试目录已存在：$fullWork（未执行任何删除）" -ForegroundColor Red
  exit 1
}
New-Item -ItemType Directory -Path $fullWork -Force | Out-Null

# -Exe 允许给绝对路径（临时构建目录）或相对工程根的路径；Join-Path 在子路径
# 本身是绝对路径时会拼出 D:\...\C:/... 这种废路径，必须分开处理。
function Resolve-ToolPath {
  param([string] $Path)
  if ([System.IO.Path]::IsPathRooted($Path)) {
    return [System.IO.Path]::GetFullPath($Path)
  }
  return [System.IO.Path]::GetFullPath((Join-Path $root $Path))
}

$exeAbs = Resolve-ToolPath $Exe
$extAbs = Resolve-ToolPath $ExtExe
$cfgAbs = Resolve-ToolPath $Config
$baseMapAbs = Resolve-ToolPath 'data/maps/baseline.txt'

# ---------------------------------------------------------------- 夹具
# 封闭小图：S 的四个方向全是墙（动作 1 = 下 = 撞墙），BFS 不可达。
# 用它才能把「撞墙自环」从「合法移动但 Q 为 0」里分离出来——baseline 上
# 动作 1 是合法下移，撞墙与正常移动的 TD 值恰好都能算出 -1，区分不开。
$walledMap = Join-Path $fullWork 'walled.txt'
Write-Utf8File $walledMap "4 4`n####`n#S##`n####`n#G##`n"

# 同尺寸改墙图：把 baseline 第 3 行的墙换一个位置，用来触发跨图后继冲突。
$variantMap = Join-Path $fullWork 'variant.txt'
Write-Utf8File $variantMap "7 7`n#######`n#S....#`n#...#.#`n#.#...#`n#.#.#.#`n#...G.#`n#######`n"

# ---------------------------------------------------------------- F01
Write-Host ''
Write-Host '--- F01 训练记录解析 ---' -ForegroundColor Cyan
$f01Dir = Join-Path $fullWork 'f01'
New-Item -ItemType Directory -Path $f01Dir -Force | Out-Null
$f01Csv = Join-Path $f01Dir 'episodes.csv'
$header = 'episode,steps,success,truncated,ep_return,epsilon,td_mean'

# 先训练 5 回合并保存一份「好记录」，作为「坏数据不得覆盖内存」的对照组。
# --map 必须给绝对路径：脚本会把 cwd 切到 $f01Dir，配置文件里的
# data/maps/baseline.txt 是相对工程根的，切过去就找不到了。
$trainInput = "2`n`n9`n`n0`n`n"
$trainRun = Invoke-WithInput -FilePath $exeAbs -InDir $f01Dir `
  -Arguments "--config=$cfgAbs --map=$baseMapAbs --set train_episodes=5" -InputText $trainInput
$goodRows = 0
if (Test-Path -LiteralPath $f01Csv) {
  $goodRows = @(Get-Content -LiteralPath $f01Csv -Encoding UTF8).Count
}
Write-Result (($trainRun.ExitCode -eq 0) -and ($goodRows -eq 6)) `
  'F01.0 预备：训练 5 回合并保存记录（表头 + 5 行）' "exit=$($trainRun.ExitCode) rows=$goodRows"

$badCases = @(
  @{ Name = '矛盾记录 success=1 且 truncated=1'; Row = '1,0,1,1,0,2,-1'; Want = 'success 与 truncated 不能同时为 1' },
  @{ Name = '未闭合 / 错位引号';                Row = '1,1,1,0,0,0.05,0"';  Want = '引号只能出现在字段开头' },
  @{ Name = 'epsilon 越界';                     Row = '1,1,1,0,0,2,0';       Want = 'epsilon 必须在 [0, 1] 内' },
  @{ Name = 'td_mean 为负';                     Row = '1,1,1,0,0,0.05,-1';   Want = 'td_mean 不能为负' },
  @{ Name = '尾部垃圾（数值字段未整串解析）';    Row = '1,1,1,0,0,0.05,0junk'; Want = '存在无法解析的数值字段' }
)
$caseIndex = 0
foreach ($case in $badCases) {
  $caseIndex++
  Write-Utf8File $f01Csv ($header + "`n" + $case.Row + "`n")
  # 10 = 加载训练记录（应当失败），9 = 再保存（内存里的 5 行仍在），0 = 退出
  $run = Invoke-WithInput -FilePath $exeAbs -InDir $f01Dir `
    -Arguments "--config=$cfgAbs" -InputText "10`n`n9`n`n0`n`n"
  $hitWant = $run.Output.Contains($case.Want)
  $hitKeep = $run.Output.Contains('内存中的训练记录保持不变')
  Write-Result ($hitWant -and $hitKeep) "F01.$caseIndex 拒绝：$($case.Name)" `
    "exit=$($run.ExitCode) want=$hitWant keep=$hitKeep"
}

# 每个用例都是独立进程（菜单是进程内状态），所以「内存里的好记录」只能这样验：
# 写一份「前一半好、后一半坏」的文件，加载必须整体失败、一行都不许落进内存
# （loadEpisodesCsv 的 tmp + swap 语义）；失败后按 9 必须报「没有训练记录」，
# 而不是把已经读进去的那半截写出去。
$mixedPath = Join-Path $f01Dir 'mixed.csv'
Write-Utf8File $mixedPath ($header + "`n" +
  '1,35,0,1,-35.000000,0.050000,0.996401' + "`n" +
  '2,0,1,1,0,2,-1' + "`n")
Copy-Item -LiteralPath $mixedPath -Destination $f01Csv -Force
$mixedSha = Get-Sha $f01Csv
$mixedRun = Invoke-WithInput -FilePath $exeAbs -InDir $f01Dir `
  -Arguments "--config=$cfgAbs" -InputText "10`n`n9`n`n0`n`n"
$noPartial = $mixedRun.Output.Contains('内存中的训练记录保持不变') -and
             $mixedRun.Output.Contains('当前没有训练记录')
$fileIntact = (Get-Sha $f01Csv) -eq $mixedSha
Write-Result ($noPartial -and $fileIntact) `
  'F01.6 坏行不产生半截记录（加载整体失败 + 按 9 无记录可写 + 原文件未被覆盖）' `
  "exit=$($mixedRun.ExitCode) noPartial=$noPartial intact=$fileIntact"

# ---------------------------------------------------------------- F02
Write-Host ''
Write-Host '--- F02 配置加载失败必须非零退出 ---' -ForegroundColor Cyan
$f02Dir = Join-Path $fullWork 'f02'
New-Item -ItemType Directory -Path $f02Dir -Force | Out-Null
$badCfg = Join-Path $f02Dir 'bad.txt'
Write-Utf8File $badCfg "alpha=oops`n"
$missingCfg = Join-Path $f02Dir 'nope.txt'

$r1 = Invoke-Tool -FilePath $exeAbs -ArgList @("--config=$badCfg", '--print-config') `
  -LogPath (Join-Path $f02Dir 'r1.log')
Write-Result (($r1.ExitCode -ne 0) -and $r1.Output.Contains('显式指定的配置文件')) `
  'F02.1 显式 --config 内容损坏 → 非零退出' "exit=$($r1.ExitCode)"

$r2 = Invoke-Tool -FilePath $exeAbs -ArgList @("--config=$missingCfg", '--print-config') `
  -LogPath (Join-Path $f02Dir 'r2.log')
Write-Result (($r2.ExitCode -ne 0) -and $r2.Output.Contains('无法打开')) `
  'F02.2 显式 --config 文件不存在 → 非零退出' "exit=$($r2.ExitCode)"

# 隐式默认配置：在一个没有 config.txt 的空目录里跑，只允许「不存在」这一种降级。
$emptyDir = Join-Path $f02Dir 'empty'
New-Item -ItemType Directory -Path $emptyDir -Force | Out-Null
$r3 = Invoke-Tool -FilePath $exeAbs -ArgList @('--print-config') `
  -LogPath (Join-Path $f02Dir 'r3.log') -InDir $emptyDir
Write-Result (($r3.ExitCode -eq 0) -and $r3.Output.Contains('未找到默认配置文件')) `
  'F02.3 隐式默认配置缺失 → 提示并使用内置默认（exit 0）' "exit=$($r3.ExitCode)"

# 同一目录里放一份坏 config.txt：文件存在却读不了，这是错误的写法，不许降级。
Write-Utf8File (Join-Path $emptyDir 'config.txt') "alpha=oops`n"
$r4 = Invoke-Tool -FilePath $exeAbs -ArgList @('--print-config') `
  -LogPath (Join-Path $f02Dir 'r4.log') -InDir $emptyDir
Write-Result (($r4.ExitCode -ne 0) -and $r4.Output.Contains('存在但无法读取或解析失败')) `
  'F02.4 隐式默认配置存在但损坏 → 非零退出（不静默降级）' "exit=$($r4.ExitCode)"

$r5 = Invoke-Tool -FilePath $exeAbs -ArgList @("--config=$cfgAbs", '--print-config') `
  -LogPath (Join-Path $f02Dir 'r5.log')
Write-Result (($r5.ExitCode -eq 0) -and $r5.Output.Contains('alpha=0.1')) `
  'F02.5 正常配置路径不受影响（exit 0 且打印生效参数）' "exit=$($r5.ExitCode)"

# ---------------------------------------------------------------- T01
Write-Host ''
Write-Host '--- T01 参数快照精度 ---' -ForegroundColor Cyan
$t01Dir = Join-Path $fullWork 't01'
New-Item -ItemType Directory -Path $t01Dir -Force | Out-Null
$snap1 = Join-Path $t01Dir 's1.txt'
$snap2 = Join-Path $t01Dir 's2.txt'
# 0.123456789012345 有 15 位有效数字，12 位精度会截成 0.123456789012，
# 这正是评审指出的「读回来就不是原来那个值」。
$t1 = Invoke-Tool -FilePath $exeAbs -ArgList @("--config=$cfgAbs",
  '--set', 'alpha=0.123456789012345', '--set', 'gamma=0.745', "--out=$snap1") `
  -LogPath (Join-Path $t01Dir 't1.log')
$snapText = ''
if (Test-Path -LiteralPath $snap1) {
  $snapText = [System.IO.File]::ReadAllText($snap1, [System.Text.UTF8Encoding]::new($false))
}
$alphaLine = ($snapText -split "`n" | Where-Object { $_ -like 'alpha = *' })
Write-Result (($t1.ExitCode -eq 0) -and $alphaLine.Trim() -eq 'alpha = 0.123456789012345') `
  'T01.1 参数快照写出 15 位有效数字不丢位' "exit=$($t1.ExitCode) line=$($alphaLine.Trim())"

# 拿快照当配置文件再生成一份快照：两次必须逐字节一致（真往返，不是近似）。
$t2 = Invoke-Tool -FilePath $exeAbs -ArgList @("--config=$snap1", "--out=$snap2") `
  -LogPath (Join-Path $t01Dir 't2.log')
Write-Result (($t2.ExitCode -eq 0) -and ((Get-Sha $snap1) -eq (Get-Sha $snap2))) `
  'T01.2 快照 → 配置 → 快照 逐字节往返一致' "exit=$($t2.ExitCode)"

# 但干净值不能因为追求精度被打成 0.10000000000000001：那会毁掉归档回归。
$clean = ''
if ($snapText) {
  $clean = ($snapText -split "`n" | Where-Object { $_ -like 'gamma = *' })
}
Write-Result ($clean.Trim() -eq 'gamma = 0.745') `
  'T01.3 干净值仍用最短写法（不被 max_digits10 撑成 17 位长尾）' "line=$($clean.Trim())"

# ---------------------------------------------------------------- X01
Write-Host ''
Write-Host '--- X01 SARSA 撞墙自环 ---' -ForegroundColor Cyan
$x01Dir = Join-Path $fullWork 'x01'
New-Item -ItemType Directory -Path $x01Dir -Force | Out-Null
$sarsaQ = Join-Path $x01Dir 'sarsa_q.txt'
$sarsaCsv = Join-Path $x01Dir 'sarsa_eps.csv'
$qLearnQ = Join-Path $x01Dir 'q_q.txt'
$qLearnCsv = Join-Path $x01Dir 'q_eps.csv'

# alpha=1、初始 Q=0 ⇒ Q(s,a) = r + gamma*Q(s',a') 一步到底，可以直接手算。
# epsilon=1 ⇒ 纯随机；1 回合、单步上限 1 ⇒ 恰好一次 TD 更新。
$commonArgs = @('--task=train', "--map=$walledMap", '--quiet',
  '--set', 'alpha=1', '--set', 'gamma=0.9', '--set', 'epsilon=1',
  '--set', 'train_episodes=1', '--set', 'max_steps=1', '--set', 'max_steps_multiplier=1',
  '--set', 'step_reward=-1', '--set', 'wall_reward=-1', '--set', 'goal_reward=0', '--seed=1')

$x1 = Invoke-Tool -FilePath $extAbs -ArgList ($commonArgs + @('--algo=sarsa',
  "--save-q=$sarsaQ", "--episodes=$sarsaCsv")) -LogPath (Join-Path $x01Dir 'sarsa.log')
$x2 = Invoke-Tool -FilePath $extAbs -ArgList ($commonArgs + @('--algo=q',
  "--save-q=$qLearnQ", "--episodes=$qLearnCsv")) -LogPath (Join-Path $x01Dir 'q.log')

$sarsaRows = @()
if (Test-Path -LiteralPath $sarsaCsv) {
  $sarsaRows = @(Get-Content -LiteralPath $sarsaCsv -Encoding UTF8)
}
$qRows = @()
if (Test-Path -LiteralPath $qLearnQ) {
  $qRows = @(Get-Content -LiteralPath $qLearnQ -Encoding UTF8)
}
# Q 表数据行格式「state action q」；注释/结构行都以 # 或关键字开头。
$sarsaNonZero = @()
$qNonZero = @()
if (Test-Path -LiteralPath $sarsaQ) {
  $sarsaNonZero = @(Get-Content -LiteralPath $sarsaQ -Encoding UTF8 |
    Where-Object { $_ -match '^\d+ \d+ ' -and ($_ -split ' ')[2] -ne '0' })
}
if (Test-Path -LiteralPath $qLearnQ) {
  $qNonZero = @(Get-Content -LiteralPath $qLearnQ -Encoding UTF8 |
    Where-Object { $_ -match '^\d+ \d+ ' -and ($_ -split ' ')[2] -ne '0' })
}

Write-Result (($x1.ExitCode -eq 0) -and ($sarsaRows.Count -eq 2)) `
  'X01.1 SARSA 单回合逐回合 CSV 生成（表头 + 1 行）' "exit=$($x1.ExitCode) rows=$($sarsaRows.Count)"

# 从 (2,2) 出发，撞墙动作为动作 1（下）；alpha=1、Q 初值 0、r=-1、自环 ⇒ Q = -1。
$hitWallEntry = ($sarsaNonZero.Count -eq 1) -and ($sarsaNonZero[0] -eq '5 1 -1')
Write-Result $hitWallEntry 'X01.2 SARSA 撞墙动作的 Q 手算 = -1（state 5 动作 1）' `
  "nonzero=[$($sarsaNonZero -join '; ')]"

$sarsaData = if ($sarsaRows.Count -eq 2) { $sarsaRows[1] } else { '' }
# 列序：episode,steps,success,truncated,ep_return,epsilon,td_mean
$sarsaCols = $sarsaData -split ','
$tdOk = ($sarsaCols.Count -eq 7) -and ($sarsaCols[6] -eq '1.000000')
$retOk = ($sarsaCols.Count -eq 7) -and ($sarsaCols[4] -eq '-1.000000')
Write-Result ($tdOk -and $retOk) `
  'X01.3 td_mean = 1.000000 且 ep_return = -1.000000（恰一次 TD 更新）' "row=$sarsaData"

Write-Result (($x2.ExitCode -eq 0) -and ($qNonZero.Count -eq 0)) `
  'X01.4 同参数 Q-learning 仍过滤撞墙：Q 表无非零项（原数值路径未变）' `
  "exit=$($x2.ExitCode) nonzero=$($qNonZero.Count)"

$qData = if ($qRows.Count -ge 2) { '' } else { '' }
if (Test-Path -LiteralPath $qLearnCsv) {
  $lr = @(Get-Content -LiteralPath $qLearnCsv -Encoding UTF8)
  if ($lr.Count -eq 2) { $qData = $lr[1] }
}
$qCols = $qData -split ','
$qTdOk = ($qCols.Count -eq 7) -and ($qCols[6] -eq '0.000000')
Write-Result $qTdOk 'X01.5 Q-learning 同场景 td_mean = 0（撞墙不产生更新）' "row=$qData"

# ---------------------------------------------------------------- X02
Write-Host ''
Write-Host '--- X02 表示 B 跨图冲突 ---' -ForegroundColor Cyan
$x02Dir = Join-Path $fullWork 'x02'
New-Item -ItemType Directory -Path $x02Dir -Force | Out-Null
$rSelf = Invoke-Tool -FilePath $extAbs -ArgList @('--task=repr-conflict',
  '--base', (Join-Path $root 'data/maps/baseline.txt'),
  '--map', (Join-Path $root 'data/maps/baseline.txt')) -LogPath (Join-Path $x02Dir 'self.log')
Write-Result (($rSelf.ExitCode -eq 0) -and $rSelf.Output.Contains('[跨图冲突]') -and
  $rSelf.Output.Contains('条件冲突率=0.000000')) `
  'X02.1 同一张图自比：条件冲突率 0' "exit=$($rSelf.ExitCode)"

$rCross = Invoke-Tool -FilePath $extAbs -ArgList @('--task=repr-conflict',
  '--base', (Join-Path $root 'data/maps/baseline.txt'), '--map', $variantMap) `
  -LogPath (Join-Path $x02Dir 'cross.log')
# 只改了一处墙：共同 key 必 >0，且「后继 key 冲突」必 >0（同一相对偏移下
# 两图的下一个格子不再是同一种格子）。
$crossOk = ($rCross.ExitCode -eq 0) -and $rCross.Output.Contains('共同 key=1') -and
           ($rCross.Output -notmatch '共同 key=0 ') -and
           ($rCross.Output -notmatch '后继冲突=0 ')
Write-Result $crossOk 'X02.2 同尺寸改墙图：共同 key > 0 且检出后继冲突' `
  "exit=$($rCross.ExitCode)"

$threeParts = $rCross.Output.Contains('合法动作冲突=') -and
              $rCross.Output.Contains('后继冲突=') -and
              $rCross.Output.Contains('最优动作冲突=')
Write-Result $threeParts 'X02.3 输出三类冲突分项（合法动作 / 后继 / 最优动作）' ''

# 单图冲突率必须是 0 附近，这一条是「不能拿它支持跨图结论」的证据，
# 而不是「表示 B 很好」的证据。
$rBoth = $rCross.Output
$singleZero = ($rBoth -match '单图冲突率\] base=0\.000000') -and
              ($rBoth -match 'other=0\.000000')
Write-Result $singleZero 'X02.4 单图冲突率恒 0（固定目标下相对偏移唯一确定格位）' ''

Write-Result $rBoth.Contains('本身不支持任何跨图结论') `
  'X02.5 输出自带口径说明，避免被误读成跨图结论' ''

# ---------------------------------------------------------------- P0 删除边界
# 这一组不真跑删除：只把 WorkDir 判定函数套在一组危险输入上，断言它必须拒绝。
# 危险输入对应上一轮实测能穿过旧 guard 的三类：结果根目录、同前缀兄弟目录、
# 以及用 .. 逃出 results 的路径。
Write-Host ''
Write-Host '--- P0-01 WorkDir 删除边界 ---' -ForegroundColor Cyan

$guardCases = @(
  @{ Dir = 'results';               Why = '结果根目录本身' },
  @{ Dir = 'results_backup';        Why = '同前缀兄弟目录' },
  @{ Dir = 'results\..\data';       Why = '用 .. 逃出 results' },
  @{ Dir = 'results\..\results';    Why = '绕一圈回到结果根目录' },
  @{ Dir = 'results\generalization'; Why = '既有的正式结果子目录（无测试标记）' }
)
$badCount = 0
foreach ($gc in $guardCases) {
  $g = Test-P6WorkDir -Root $root -Candidate $gc.Dir
  if (-not $g.Ok) { ++$badCount }
  Write-Result (-not $g.Ok) "P0.1 拒绝 -WorkDir $($gc.Dir)（$($gc.Why)）" "ok=$($g.Ok)"
}
Write-Result ($badCount -eq $guardCases.Count) `
  'P0.2 全部危险输入均在删除前被拒' "$badCount/$($guardCases.Count)"

$goodGuard = Test-P6WorkDir -Root $root -Candidate 'results\_selftest_p6'
Write-Result $goodGuard.Ok 'P0.3 合法的专属测试目录仍被放行' "ok=$($goodGuard.Ok)"

# ---------------------------------------------------------------- P1 来源往返
# 三组断言对应 P1-01（unknown 往返）、P1-02（非默认参数与含空格路径）、
# P1-03（CSV 与 sidecar 的内容绑定）。全部走真实 CLI 与真实文件。
Write-Host ''
Write-Host '--- P1-01/02/03 训练来源元数据 ---' -ForegroundColor Cyan
$srcDir = Join-Path $fullWork 'source'
New-Item -ItemType Directory -Path $srcDir -Force | Out-Null
# 含空格的路径：这是上一轮被空白切词吞掉的那一类来源。
$spacedMapDir = Join-Path $srcDir 'maps with space'
New-Item -ItemType Directory -Path $spacedMapDir -Force | Out-Null
$spacedMap = Join-Path $spacedMapDir 'a b.txt'
Copy-Item -LiteralPath $baseMapAbs -Destination $spacedMap -Force

$qSrc = Join-Path $srcDir 'q_known.txt'
$saveSpaced = Invoke-Tool -FilePath $exeAbs -InDir $srcDir `
  -ArgList @("--config=$cfgAbs", "--map=$spacedMap", '--train', '--set', 'train_episodes=5',
             '--set', 'epsilon=0.05', '--set', 'epsilon_min=0.01', '--set', 'max_steps=17',
             "--save-q=$qSrc") `
  -LogPath (Join-Path $srcDir 'save.log')
$qText = ''
if (Test-Path -LiteralPath $qSrc) {
  $qText = [System.IO.File]::ReadAllText($qSrc, [System.Text.UTF8Encoding]::new($false))
}
$metaLine = ($qText -split "`n" | Where-Object { $_ -like '# meta *' }) -join ''
$hasEps = $metaLine -match 'epsilon=0\.05( |$)'
$hasMin = $metaLine -match 'epsilon_min=0\.01( |$)'
$hasSteps = $metaLine -match 'max_steps=17( |$)'
# 含空格的路径必须整体完好地出现在一个 key=value 里（空格写成 %20），
# 不能被切词成 'maps'。
$hasPath = ($metaLine -match 'map_path=\S*maps%20with%20space\S*a%20b\.txt')
Write-Result (($saveSpaced.ExitCode -eq 0) -and $hasEps -and $hasMin -and $hasSteps -and $hasPath) `
  'P1.1 非默认 epsilon / 下限 / 步数上限与含空格路径都写进 meta' `
  "exit=$($saveSpaced.ExitCode) eps=$hasEps min=$hasMin steps=$hasSteps path=$hasPath"

# 读回：--demo 打印的来源必须与原值一致，而不是 Config 默认值（epsilon=1 等）。
$reloadSpaced = Invoke-Tool -FilePath $exeAbs `
  -ArgList @("--config=$cfgAbs", "--map=$spacedMap", "--demo", "--load-q=$qSrc") `
  -LogPath (Join-Path $srcDir 'reload.log') -InDir $srcDir
$shown = $reloadSpaced.Output
$roundTripOk = $shown.Contains('epsilon=0.05') -and $shown.Contains('epsilon_min=0.01') -and
               $shown.Contains('max_steps=17') -and $shown.Contains('a b.txt')
Write-Result (($reloadSpaced.ExitCode -eq 0) -and $roundTripOk) `
  'P1.2 保存后读回仍是原值（不被 Config 默认值代填，路径不截断）' `
  "exit=$($reloadSpaced.ExitCode)"

# unknown 往返：把 meta 行换成 source=unknown，重载必须仍标未知，
# 且不出现 alpha/episodes 之类的"历史"数字。
$qUnknown = Join-Path $srcDir 'q_unknown.txt'
$lines = [System.IO.File]::ReadAllLines($qSrc)
$outLines = New-Object System.Collections.Generic.List[string]
foreach ($l in $lines) {
  if ($l -like '# meta *') {
    $outLines.Add('# meta source=unknown map_hash=' + ($l -replace '.*map_hash=([0-9a-f]+).*', '$1'))
  }
  else { $outLines.Add($l) }
}
[System.IO.File]::WriteAllLines($qUnknown, $outLines, [System.Text.UTF8Encoding]::new($false))
$reloadUnknown = Invoke-Tool -FilePath $exeAbs `
  -ArgList @("--config=$cfgAbs", "--map=$spacedMap", "--demo", "--load-q=$qUnknown") `
  -LogPath (Join-Path $srcDir 'unknown.log') -InDir $srcDir
$unknownShown = Get-SourceBlock $reloadUnknown.Output
$stillUnknown = $unknownShown.Contains('来源：未知') -and (-not $unknownShown.Contains('episodes=2000'))
Write-Result (($reloadUnknown.ExitCode -eq 0) -and $stillUnknown) `
  'P1.3 unknown 重载后仍是 unknown（不出现默认 alpha/episodes 冒充历史）' `
  "exit=$($reloadUnknown.ExitCode)"

# 坏 meta：map_hash 后面粘中文说明、alpha 写成非数字 —— 不能变成可信来源。
$qBadMeta = Join-Path $srcDir 'q_badmeta.txt'
$badLines = New-Object System.Collections.Generic.List[string]
foreach ($l in [System.IO.File]::ReadAllLines($qSrc)) {
  if ($l -like '# meta *') {
    $badLines.Add('# meta source=known alpha=oops gamma=0.9 map_hash=notahash（说明文字）')
  }
  else { $badLines.Add($l) }
}
[System.IO.File]::WriteAllLines($qBadMeta, $badLines, [System.Text.UTF8Encoding]::new($false))
$reloadBad = Invoke-Tool -FilePath $exeAbs `
  -ArgList @("--config=$cfgAbs", "--map=$spacedMap", "--demo", "--load-q=$qBadMeta") `
  -LogPath (Join-Path $srcDir 'badmeta.log') -InDir $srcDir
$badShown = Get-SourceBlock $reloadBad.Output
# 只有 gamma=0.9 是合法字段，它应当被保留；alpha=oops 与非十六进制 hash 必须被丢弃，
# 且不得被 Config 默认值（alpha=0.1）顶替成"历史"。
$badRejected = (-not $badShown.Contains('alpha=0.1')) -and
               (-not $badShown.Contains('notahash')) -and
               ($badShown.Contains('gamma=0.9'))
Write-Result (($reloadBad.ExitCode -eq 0) -and $badRejected) `
  'P1.4 坏 meta（非法数字 / 非十六进制 hash）不被当成可信来源' `
  "exit=$($reloadBad.ExitCode)"

# sidecar 绑定：训练 → 保存记录 → 改同名 CSV 的正文 → 重载必须报「不匹配」。
$sideDir = Join-Path $srcDir 'sidecar'
New-Item -ItemType Directory -Path $sideDir -Force | Out-Null
$sideCsv = Join-Path $sideDir 'episodes.csv'
$sideRun = Invoke-WithInput -FilePath $exeAbs -InDir $sideDir `
  -Arguments "--config=$cfgAbs --map=$baseMapAbs --set train_episodes=5" `
  -InputText "2`n`n9`n`n0`n`n"
$sideMetaPath = $sideCsv + '.meta.txt'
$sideWritten = (Test-Path -LiteralPath $sideMetaPath) -and
               ([System.IO.File]::ReadAllText($sideMetaPath).Contains('csv_sha256'))
Write-Result (($sideRun.ExitCode -eq 0) -and $sideWritten) `
  'P1.5 保存训练记录时写出带 csv_sha256 的 sidecar' "exit=$($sideRun.ExitCode)"

$reloadSide = Invoke-WithInput -FilePath $exeAbs -InDir $sideDir `
  -Arguments "--config=$cfgAbs" -InputText "10`n`n0`n`n"
$sideOk = $reloadSide.Output.Contains('sidecar 校验通过')
Write-Result $sideOk 'P1.6 重启后加载同名 CSV：sidecar 校验通过并恢复归属' "ok=$sideOk"

# 用一份内容不同的 7 列 CSV 覆盖同名文件，旧 sidecar 不得再被当成有效出处。
$rows = @('episode,steps,success,truncated,ep_return,epsilon,td_mean')
for ($i = 1; $i -le 7; $i++) {
  $rows += "$i,5,0,1,-5.000000,0.050000,0.500000"
}
Write-Utf8File $sideCsv ($rows -join "`n")
$reloadStale = Invoke-WithInput -FilePath $exeAbs -InDir $sideDir `
  -Arguments "--config=$cfgAbs" -InputText "10`n`n0`n`n"
$staleDetected = $reloadStale.Output.Contains('不匹配') -and
                 $reloadStale.Output.Contains('来源未知') -and
                 (-not $reloadStale.Output.Contains('sidecar 校验通过'))
Write-Result $staleDetected 'P1.7 同名 CSV 被替换后旧 sidecar 被判为错配，不再显示旧来源' `
  "ok=$staleDetected"

# 未知来源保存时必须把旧 sidecar 改写成 source=unknown，不能留着旧出处。
$rows2 = @('episode,steps,success,truncated,ep_return,epsilon,td_mean')
for ($i = 1; $i -le 4; $i++) {
  $rows2 += "$i,6,0,1,-6.000000,0.050000,0.400000"
}
Write-Utf8File $sideCsv ($rows2 -join "`n")
$unknownSave = Invoke-WithInput -FilePath $exeAbs -InDir $sideDir `
  -Arguments "--config=$cfgAbs" -InputText "10`n`n9`n`n0`n`n"
$sideNow = ''
if (Test-Path -LiteralPath $sideMetaPath) {
  $sideNow = [System.IO.File]::ReadAllText($sideMetaPath)
}
$unknownOverwrite = ($unknownSave.ExitCode -eq 0) -and $sideNow.Contains('source = unknown')
Write-Result $unknownOverwrite 'P1.8 未知来源保存时 sidecar 被原子改写为 source=unknown' `
  "exit=$($unknownSave.ExitCode)"

# ---------------------------------------------------------------- A01 平局
Write-Host ''
Write-Host '--- A01 近似并列候选集合 ---' -ForegroundColor Cyan
$tieLog = Join-Path $fullWork 'tie.log'
$tieRun = Invoke-Tool -FilePath $extAbs -ArgList @('--task=tie-probe', '--seed=1',
  '--eval-runs=1000') -LogPath $tieLog
$tieText = $tieRun.Output
# 两行分别对应「1.0 vs 1.0+5e-13」和交换枚举后的同一对；都必须两边都抽到。
$bothChosen = ($tieText -match 'U=1\.0,D=1\.0\+5e-13 draws=1000 U=([1-9]\d*) D=([1-9]\d*)') -and
              ($tieText -match 'U=1\.0\+5e-13,D=1\.0 draws=1000 U=([1-9]\d*) D=([1-9]\d*)')
$dominant = $tieText -match 'U=2\.0,D=1\.0 draws=1000 U=1000 D=0'
Write-Result (($tieRun.ExitCode -eq 0) -and $bothChosen -and $dominant) `
  'A01.1 近似并列两动作都可被选中，交换枚举顺序亦然；明显不等的仍取大值' `
  "exit=$($tieRun.ExitCode)"

# ---------------------------------------------------------------- P2-06 奖励尺度
Write-Host ''
Write-Host '--- P2-06 奖励尺度边界 ---' -ForegroundColor Cyan
$huge = Invoke-Tool -FilePath $exeAbs `
  -ArgList @("--config=$cfgAbs", '--train', '--set', 'step_reward=1e308',
             '--set', 'gamma=1', '--set', 'train_episodes=1', '--seed=1') `
  -LogPath (Join-Path $fullWork 'huge.log')
$hugeOk = ($huge.ExitCode -ne 0) -and $huge.Output.Contains('奖励绝对值不能超过')
Write-Result $hugeOk 'P2.1 1e308 的奖励在训练前被拒（不再输出 ret=inf 并退出 0）' `
  "exit=$($huge.ExitCode)"

$normal = Invoke-Tool -FilePath $exeAbs `
  -ArgList @("--config=$cfgAbs", '--train', '--set', 'train_episodes=1', '--seed=1') `
  -LogPath (Join-Path $fullWork 'normal.log')
Write-Result (($normal.ExitCode -eq 0) -and ($normal.Output -notmatch 'inf')) `
  'P2.2 正常奖励尺度不受影响（1 回合训练退出 0、回报有限）' "exit=$($normal.ExitCode)"

# ---------------------------------------------------------------- 汇总
Write-Host ''
Write-Host ("===== p6 结果：通过 {0} / 失败 {1} =====" -f $script:passed, $script:failed) `
  -ForegroundColor Cyan

if (-not $Keep) {
  Remove-Item -LiteralPath $fullWork -Recurse -Force -ErrorAction SilentlyContinue
}
else {
  Write-Host "（产物保留在 $fullWork）"
}

if ($script:failed -eq 0) {
  Write-Host '[done ] 全部通过' -ForegroundColor Green
  exit 0
}
Write-Host '[done ] 有失败项' -ForegroundColor Red
exit 1
