#Requires -Version 5.1
<#
    sweep.ps1 -- 参数扫描的批量驱动（方案 B）
    按「配置 × 地图 × seed」三层循环产生批次目录

    做的事：
        遍历 <ConfigDir>\*.txt  ×  <MapDir>\*.txt  ×  若干 seed，逐个调用
            robot.exe --config=<文件> --map=<地图> --seed=<n> --out=<批次>\<用例>\<地图>\config_s<n>.txt --batch
        并产生 results\<Tag>-<时间戳>\<用例名>\<map_id>\ 这样的批次目录。

    为什么这么设计：
        * 不覆盖工程根目录的 config.txt（方案 A 的事故源）；
        * 每个批次一个时间戳目录，重跑不覆盖历史；
        * 每次运行的生效参数以 --out 快照落盘，参数与结果同目录（"路径即身份"）；
        * 地图单独一层目录：同一 case 下快照不会互相覆盖；
        * 单个用例失败只记 Warning，不中断整批（课程实验最常见的浪费是"一个错停掉 20 个"）；
        * 批次目录写 run_meta.txt：源码 commit、exe 的 SHA-256、每张输入图的 SHA-256 前 16 位、
          完整命令行。换代码或换一张图结果就不可比，没有这几项事后分不清两批的差别在哪。

    用法（在工程根目录执行）：
        powershell -ExecutionPolicy Bypass -File scripts\sweep.ps1
        powershell -File scripts\sweep.ps1 -Seeds 1,2,3
        powershell -File scripts\sweep.ps1 -Seeds "1,2,3"
        powershell -File scripts\sweep.ps1 -Config .\configs\baseline.txt -Tag main
        powershell -File scripts\sweep.ps1 -ConfigDir .\configs -Tag eps
        powershell -File scripts\sweep.ps1 -Maps .\data\maps\baseline.txt
        powershell -File scripts\sweep.ps1 -MapDir .\data\maps\_edge -Tag edge
#>
[CmdletBinding()]
param(
  [string] $Exe = ".\build\robot.exe",
  [string] $ConfigDir = ".\configs",
  # 只跑单个配置文件（主实验常用：-Config .\configs\baseline.txt）；
  # 给了它就不再遍历 ConfigDir，避免主实验批次混进参数扫描用例。
  [string] $Config = '',
  # 主实验的地图维度：默认遍历 data\maps 下全部 *.txt（不递归，_edge 子目录自动排除）。
  [string] $MapDir = ".\data\maps",
  # 也可显式指定地图（逗号分隔），与 -MapDir 二选一，-Maps 优先。
  [string] $Maps = "",
  # 用字符串数组接：-Seeds 1,2,3 传进来是 3 个元素，-Seeds "1,2,3" 是 1 个，
  # 两种写法都要能用，所以统一先 join 再按分隔符切。直接声明 [int[]] 时
  # pwsh -File 会把 "1,2" 强转成一个离谱的数字（踩过）。
  [string[]] $Seeds = @("1", "2", "3", "4", "5"),
  [string] $OutRoot = ".\results",
  [string] $Tag = "sweep"
)

$seedList = @((($Seeds -join ',') -split '[,;\s]+') | Where-Object { $_ -ne '' } | ForEach-Object { [int]$_ })
if ($seedList.Count -eq 0) {
  Write-Host "[ERROR] no valid seed in -Seeds '$Seeds'" -ForegroundColor Red
  exit 1
}

# 保持 Continue：原生命令的非零退出码不会抛异常，统一用 $LASTEXITCODE 判定，
# 这样"某一次失败"不会把整批扫描带走。
$ErrorActionPreference = 'Continue'

if (-not (Test-Path -LiteralPath $Exe -PathType Leaf)) {
  Write-Host "[ERROR] executable not found: $Exe  (run build.bat first)" -ForegroundColor Red
  exit 1
}

# 配置清单：-Config 单文件优先；否则遍历 -ConfigDir 下全部 *.txt。
if ($Config -ne '') {
  if (-not (Test-Path -LiteralPath $Config -PathType Leaf)) {
    Write-Host "[ERROR] config not found: $Config" -ForegroundColor Red
    exit 1
  }
  $configs = @(Get-Item -LiteralPath $Config)
}
else {
  if (-not (Test-Path -LiteralPath $ConfigDir -PathType Container)) {
    Write-Host "[ERROR] config directory not found: $ConfigDir" -ForegroundColor Red
    exit 1
  }
  $configs = @(Get-ChildItem -LiteralPath $ConfigDir -Filter *.txt -File | Sort-Object Name)
  if ($configs.Count -eq 0) {
    Write-Host "[ERROR] no *.txt found under $ConfigDir" -ForegroundColor Red
    exit 1
  }
}

# 地图清单：-Maps 显式给出优先；否则用 -MapDir 下全部 *.txt。
# 不递归是有意的：data\maps\_edge\ 里的边界用例（不可达等）不应混进主实验均值。
$mapFiles = @()
if ($Maps -ne '') {
  foreach ($m in @($Maps -split '[,;]+' | Where-Object { $_ -ne '' })) {
    $trimmed = $m.Trim()
    # 只用 Test-Path 校验，不 Resolve-Path：Resolve 出来的是中文绝对路径，
    # 写进快照会成乱码（main(argv) 在 Windows 是 ANSI，这里必须传相对路径）。
    if (-not (Test-Path -LiteralPath $trimmed -PathType Leaf)) {
      Write-Host "[ERROR] map not found: $trimmed" -ForegroundColor Red
      exit 1
    }
    $mapFiles += $trimmed
  }
}
else {
  if (-not (Test-Path -LiteralPath $MapDir -PathType Container)) {
    Write-Host "[ERROR] map directory not found: $MapDir" -ForegroundColor Red
    exit 1
  }
  # 用「-MapDir 相对路径 + 文件名」拼，而不是 Resolve-Path 的绝对路径：
  # main(argv) 在 Windows 上是 ANSI 编码，中文绝对路径（含中文目录名的绝对路径）
  # 写进快照会变成乱码，且跨编码读取有风险。相对路径全 ASCII，且程序要求 cwd=工程根目录。
  $mapFiles = @(Get-ChildItem -LiteralPath $MapDir -Filter *.txt -File |
    Sort-Object Name | ForEach-Object { Join-Path $MapDir $_.Name })
}
if ($mapFiles.Count -eq 0) {
  Write-Host "[ERROR] no map (*.txt) found; use -Maps or -MapDir" -ForegroundColor Red
  exit 1
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$batchDir = Join-Path $OutRoot ("{0}-{1}" -f $Tag, $stamp)
New-Item -ItemType Directory -Path $batchDir -Force | Out-Null
Write-Host "[batch] $batchDir"
Write-Host ("[plan ] {0} config(s) x {1} map(s) x {2} seed(s)" -f $configs.Count, $mapFiles.Count, $seedList.Count)

# 地图清单也落一份：报告里“这次用了哪几张图”能直接引用
$mapLines = @()
foreach ($m in $mapFiles) {
  $mid = [System.IO.Path]::GetFileNameWithoutExtension($m)
  $mapLines += ($mid + "`t" + $m)
}
Set-Content -LiteralPath (Join-Path $batchDir 'maps.txt') -Value $mapLines -Encoding UTF8

# 运行记录：源码版本、可执行文件哈希、每张输入图的哈希、完整命令行。
# 没有这几项，事后无法区分「同一份源码重跑」与「换过代码/换过图」的批次。
$exeHash = ''
if (Test-Path -LiteralPath $Exe -PathType Leaf) {
  $exeHash = (Get-FileHash -LiteralPath $Exe -Algorithm SHA256).Hash
}
# 不在 git 仓库里（或没装 git）就写 unavailable，不猜
$srcCommit = 'unavailable'
try {
  $gitOut = & git -C (Get-Location) rev-parse HEAD 2>$null
  if ($LASTEXITCODE -eq 0 -and $gitOut) { $srcCommit = "$gitOut".Trim() }
}
catch { $srcCommit = 'unavailable' }

$metaLines = @(
  '# 批次运行记录',
  ("时间        = {0}" -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')),
  ("src_commit  = {0}" -f $srcCommit),
  ("exe         = {0}" -f $Exe),
  ("exe_sha256  = {0}" -f $exeHash),
  ("config      = {0}" -f (($configs | ForEach-Object { $_.FullName }) -join ' / ')),
  ("seeds       = {0}" -f ($seedList -join '/')),
  ("maps        = {0}" -f $mapFiles.Count),
  ("command     = powershell -ExecutionPolicy Bypass -File scripts\sweep.ps1 -Config {0} -MapDir {1} -Seeds `"{2}`" -Tag {3}" -f `
      $Config, $MapDir, ($seedList -join ','), $Tag),
  '',
  '地图 SHA-256 前 16 位（换一张图结果就不可比，源图是输入的一部分）：'
)
foreach ($m in $mapFiles) {
  $tag = 'missing'
  if (Test-Path -LiteralPath $m -PathType Leaf) {
    $tag = (Get-FileHash -LiteralPath $m -Algorithm SHA256).Hash.Substring(0, 16)
  }
  $metaLines += ("  {0}  {1}" -f $m, $tag)
}
[System.IO.File]::WriteAllLines((Join-Path $batchDir 'run_meta.txt'), $metaLines,
  (New-Object System.Text.UTF8Encoding($false)))

$total = 0
$failed = 0
foreach ($cfg in $configs) {
  $caseName = [System.IO.Path]::GetFileNameWithoutExtension($cfg.Name)
  $caseDir = Join-Path $batchDir $caseName
  New-Item -ItemType Directory -Path $caseDir -Force | Out-Null

  # 原始配置文件也留一份：事后能确认"跑的是不是这份"
  Copy-Item -LiteralPath $cfg.FullName -Destination (Join-Path $caseDir 'config_source.txt') -Force

  foreach ($map in $mapFiles) {
    # 地图单独一层目录：同一 case 下 5 张图的快照不会互相覆盖
    $mapId = [System.IO.Path]::GetFileNameWithoutExtension($map)
    $mapDir = Join-Path $caseDir $mapId
    New-Item -ItemType Directory -Path $mapDir -Force | Out-Null

    foreach ($s in $seedList) {
      $total++
      $snapshot = Join-Path $mapDir ("config_s{0}.txt" -f $s)
      $logFile = Join-Path $mapDir ("stdout_s{0}.txt" -f $s)
      Write-Host ("  -> {0} / {1}  seed={2}" -f $caseName, $mapId, $s)

      & $Exe "--config=$($cfg.FullName)" "--map=$map" "--seed=$s" "--out=$snapshot" --batch *> $logFile
      $code = $LASTEXITCODE
      if ($code -ne 0) {
        $failed++
        Write-Warning ("FAILED: {0} / {1} seed={2} (exit {3}); see {4}" -f $caseName, $mapId, $s, $code, $logFile)
      }
    }
  }
}

Write-Host ""
Write-Host ("[done ] {0} run(s), {1} failed" -f $total, $failed)
Write-Host ("[output] {0}" -f $batchDir)
if ($failed -gt 0) { exit 1 }
exit 0
