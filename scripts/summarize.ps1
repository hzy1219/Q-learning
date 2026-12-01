#Requires -Version 5.1
<#
    summarize.ps1 -- 把一批 result_s*.csv 汇总成「能直接进报告」的主表（P4 统计）

    数据来源只有一处：robot.exe --batch 写出的 20 列 CSV。
    本脚本不训练、不改原始 CSV，只做聚合，保证报告里每个数字都能追回原始行。

    目录约定（scripts/sweep.ps1 产生）：
        results/<Tag>-<时间戳>/<用例>/<map_id>/result_s<seed>.csv
    case 从相对路径第一段推断；map_id 一律取 CSV 里的 map_id 列（不靠文件名猜）。

    口径：
        eval_success_mean   : 组内每 seed 的 eval_success_rate 算术平均（seed 等权）
        step_ratio_mean     : mean(avg_steps_on_success / bfs_steps)，仅 bfs_steps > 0
                              且该 seed 成功率 > 0（成功率 0 的 seed 没有可比的步数）
        in_main_mean = 1    : bfs_steps >= 1 才进「主表均值」；bfs_steps < 0（不可达）
                              与 bfs_steps = 0（起终同格）单列，不进均值
    重复 seed（同 case、同 map、同 seed 出现多份）：保留文件路径排序后的第一份并标
        duplicate-seed，绝不静默相加。

    用法（工程根目录）：
        powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir results\main
        # 可选：-OutCsv <路径> -OutMd <路径>（默认写在批次目录下 summary.csv / summary.md）

    备注：本文件必须存为 UTF-8 with BOM（PowerShell 5.1 对无 BOM 按 GBK 解码）。
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true, Position = 0)][string] $BatchDir,
  [string] $OutCsv = '',
  [string] $OutMd = ''
)

$ErrorActionPreference = 'Stop'
try {
  [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
}
catch {
}

$script:inv = [System.Globalization.CultureInfo]::InvariantCulture

function ConvertTo-Number {
  param([string] $Text)
  if ([string]::IsNullOrWhiteSpace($Text)) { return 0.0 }
  return [double]::Parse($Text.Trim(), [System.Globalization.NumberStyles]::Float, $script:inv)
}

function Format-Fixed {
  param([double] $Value, [int] $Digits = 4)
  return $Value.ToString('F' + $Digits, $script:inv)
}

function Get-Mean {
  param([object] $Values)
  $list = @($Values)
  if ($list.Count -eq 0) { return [double]::NaN }
  $sum = 0.0
  foreach ($v in $list) { $sum += [double]$v }
  return $sum / $list.Count
}

if (-not (Test-Path -LiteralPath $BatchDir -PathType Container)) {
  Write-Host "[ERROR] batch directory not found: $BatchDir" -ForegroundColor Red
  exit 1
}

$root = (Resolve-Path -LiteralPath $BatchDir).Path
if ($root.EndsWith('\') -or $root.EndsWith('/')) {
  $root = $root.Substring(0, $root.Length - 1)
}

$files = @(Get-ChildItem -LiteralPath $root -Recurse -Filter 'result_s*.csv' -File | Sort-Object FullName)
if ($files.Count -eq 0) {
  Write-Host "[ERROR] no result_s*.csv under $root" -ForegroundColor Red
  exit 1
}

# 20 列：顺序即定义。表头不一致说明 CSV 来自旧版本或别的程序，必须暴露。
$expectedColumns = @(
  'seed', 'map_id', 'episodes', 'alpha', 'gamma', 'epsilon', 'epsilon_min', 'epsilon_decay',
  'max_steps', 'max_steps_multiplier', 'step_reward', 'goal_reward', 'wall_reward',
  'train_success_rate', 'eval_success_rate', 'avg_steps_on_success', 'avg_steps_all',
  'truncated_count', 'bfs_steps', 'path'
)

$records = New-Object System.Collections.ArrayList
$problems = New-Object System.Collections.ArrayList

foreach ($file in $files) {
  $relative = $file.FullName.Substring($root.Length).TrimStart([char[]]@('\', '/'))
  $segments = @($relative -split '[\\/]')
  $caseName = '(root)'
  if ($segments.Count -ge 2) { $caseName = $segments[0] }

  $header = @((Get-Content -LiteralPath $file.FullName -TotalCount 1 -Encoding UTF8) -split ',')
  if (($header -join ',') -ne ($expectedColumns -join ',')) {
    [void]$problems.Add("$relative：表头不是 20 列（收到 $($header.Count) 列）")
  }

  $rows = @(Import-Csv -LiteralPath $file.FullName -Encoding UTF8)

  if ($rows.Count -eq 0) {
    [void]$problems.Add("$relative：没有任何数据行")
    continue
  }

  foreach ($row in $rows) {
    [void]$records.Add([pscustomobject]@{
      Case         = $caseName
      MapId        = $row.map_id
      Seed         = [int]$row.seed
      Bfs          = [int]$row.bfs_steps
      EvalSuccess  = ConvertTo-Number $row.eval_success_rate
      TrainSuccess = ConvertTo-Number $row.train_success_rate
      AvgSuccess   = ConvertTo-Number $row.avg_steps_on_success
      AvgAll       = ConvertTo-Number $row.avg_steps_all
      Truncated    = [int]$row.truncated_count
      File         = $relative
    })
  }
}

if ($records.Count -eq 0) {
  Write-Host "[ERROR] no data row parsed under $root" -ForegroundColor Red
  exit 1
}

function Format-CsvField {
  param([string] $Text)
  if ($null -eq $Text) { $Text = '' }
  return '"' + ($Text -replace '"', '""') + '"'
}

# 分组统计
$outRows = New-Object System.Collections.ArrayList
$grouped = $records | Group-Object -Property { $_.Case + '|' + $_.MapId }

foreach ($g in ($grouped | Sort-Object { $_.Group[0].Case }, { $_.Group[0].MapId })) {
  $first = $g.Group[0]
  $case = $first.Case
  $mapId = $first.MapId
  $notes = New-Object System.Collections.ArrayList

  # 同一组内 BFS 必须一致；不一致说明同名不同图，或批次目录混了两份数据。
  $bfsValues = @($g.Group | ForEach-Object { $_.Bfs } | Sort-Object -Unique)
  $bfs = [int]$bfsValues[0]
  if ($bfsValues.Count -gt 1) {
    [void]$notes.Add('inconsistent-bfs:' + ($bfsValues -join '/'))
    Write-Warning ("{0}/{1}: bfs_steps 不一致（{2}），取第一个" -f $case, $mapId, ($bfsValues -join '/'))
  }

  # 重复 seed：保留文件路径排序后的第一份，绝不静默相加。
  $dup = @($g.Group | Group-Object -Property Seed | Where-Object { $_.Count -gt 1 })
  if ($dup.Count -gt 0) {
    [void]$notes.Add('duplicate-seed:' + (($dup | ForEach-Object { $_.Name }) -join '/'))
    Write-Warning ("{0}/{1}: 重复 seed（{2}），只保留第一份" -f $case, $mapId,
      (($dup | ForEach-Object { $_.Name }) -join '/'))
  }

  $seen = @{}
  $unique = New-Object System.Collections.ArrayList
  foreach ($r in @($g.Group | Sort-Object -Property File)) {
    if ($seen.ContainsKey($r.Seed)) { continue }
    $seen[$r.Seed] = $true
    [void]$unique.Add($r)
  }

  $successList = @($unique | ForEach-Object { $_.EvalSuccess })
  $evalMean = Get-Mean $successList
  $evalMin = [double]($successList | Measure-Object -Minimum).Minimum
  $evalMax = [double]($successList | Measure-Object -Maximum).Maximum

  # step_ratio 只在 bfs_steps > 0 且该 seed 成功率 > 0 时有意义。
  $ratioList = New-Object System.Collections.ArrayList
  if ($bfs -gt 0) {
    foreach ($r in $unique) {
      if ($r.EvalSuccess -le 0.0) { continue }
      [void]$ratioList.Add($r.AvgSuccess / $bfs)
    }
  }

  $inMain = 0
  if ($bfs -ge 1) { $inMain = 1 }
  if ($bfs -lt 0) {
    [void]$notes.Add('不可达：成功率恒 0 属预期，不进主均值')
  }
  elseif ($bfs -eq 0) {
    [void]$notes.Add('起终同格：0 步，step_ratio 无定义，不进主均值')
  }

  [void]$outRows.Add([pscustomobject]@{
    Case            = $case
    MapId           = $mapId
    Seeds           = ((@($unique | ForEach-Object { $_.Seed } | Sort-Object)) -join '/')
    NSeeds          = $unique.Count
    Bfs             = $bfs
    EvalSuccessMean = $evalMean
    EvalSuccessMin  = $evalMin
    EvalSuccessMax  = $evalMax
    StepRatioMean   = (Get-Mean $ratioList)
    AvgSuccessMean  = (Get-Mean @($unique | ForEach-Object { $_.AvgSuccess }))
    AvgAllMean      = (Get-Mean @($unique | ForEach-Object { $_.AvgAll }))
    TrainMean       = (Get-Mean @($unique | ForEach-Object { $_.TrainSuccess }))
    TruncatedSum    = [int](($unique | Measure-Object -Property Truncated -Sum).Sum)
    InMainMean      = $inMain
    Note            = (@($notes) -join '; ')
  })
}

# 写 summary.csv
$csvLines = New-Object System.Collections.ArrayList
[void]$csvLines.Add('case,map_id,seeds,n_seeds,bfs_steps,eval_success_mean,eval_success_min,' +
  'eval_success_max,step_ratio_mean,avg_steps_on_success_mean,avg_steps_all_mean,' +
  'train_success_mean,truncated_sum,in_main_mean,note')

foreach ($o in $outRows) {
  $ratioText = ''
  if (-not [double]::IsNaN($o.StepRatioMean)) { $ratioText = Format-Fixed $o.StepRatioMean 4 }
  $fields = @(
    (Format-CsvField $o.Case), (Format-CsvField $o.MapId), (Format-CsvField $o.Seeds),
    [string]$o.NSeeds, [string]$o.Bfs,
    (Format-Fixed $o.EvalSuccessMean 4), (Format-Fixed $o.EvalSuccessMin 4),
    (Format-Fixed $o.EvalSuccessMax 4), $ratioText,
    (Format-Fixed $o.AvgSuccessMean 4), (Format-Fixed $o.AvgAllMean 4),
    (Format-Fixed $o.TrainMean 4), [string]$o.TruncatedSum, [string]$o.InMainMean,
    (Format-CsvField $o.Note)
  )
  [void]$csvLines.Add(($fields -join ','))
}

# 写 summary.md（可直接贴进报告）
$batchName = Split-Path -Leaf $root
$mdLines = New-Object System.Collections.ArrayList
[void]$mdLines.Add('# 批次汇总：' + $batchName)
[void]$mdLines.Add('')
[void]$mdLines.Add('- 批次目录：`' + $root + '`')
[void]$mdLines.Add('- 生成时间：' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
[void]$mdLines.Add('- 原始文件：' + $files.Count + ' 份；数据行：' + $records.Count + ' 行；汇总组：' + $outRows.Count + ' 组')
[void]$mdLines.Add('- 口径：评估 eps=0、不更新 Q、每 seed 100 回合；')
[void]$mdLines.Add('  `step_ratio = avg_steps_on_success / bfs_steps`，只统计 `bfs_steps > 0` 且成功率 > 0 的 seed；')
[void]$mdLines.Add('  `bfs_steps < 0`（不可达）与 `bfs_steps = 0`（起终同格）单列，`in_main_mean = 0`，不进主均值。')
[void]$mdLines.Add('- 机器可读版本：同目录 `summary.csv`（`in_main_mean = 1` 才进主均值）。')
[void]$mdLines.Add('')
[void]$mdLines.Add('| 用例 | 地图 | seeds | n | BFS | 成功率均值 | 成功率区间 | step_ratio | 成功平均步数 | 截断 | 进主均值 | 备注 |')
[void]$mdLines.Add('| :--- | :--- | :--- | ---: | ---: | ---: | :--- | ---: | ---: | ---: | :---: | :--- |')

foreach ($o in $outRows) {
  $succText = (Format-Fixed ($o.EvalSuccessMean * 100.0) 2) + '%'
  $rangeText = (Format-Fixed ($o.EvalSuccessMin * 100.0) 2) + '% ~ ' +
               (Format-Fixed ($o.EvalSuccessMax * 100.0) 2) + '%'
  $ratioText = '—'
  if (-not [double]::IsNaN($o.StepRatioMean)) { $ratioText = Format-Fixed $o.StepRatioMean 3 }
  $noteText = $o.Note -replace '\|', '/'
  [void]$mdLines.Add('| ' + $o.Case + ' | ' + $o.MapId + ' | ' + $o.Seeds + ' | ' + $o.NSeeds +
    ' | ' + $o.Bfs + ' | ' + $succText + ' | ' + $rangeText + ' | ' + $ratioText +
    ' | ' + (Format-Fixed $o.AvgSuccessMean 3) + ' | ' + $o.TruncatedSum +
    ' | ' + $o.InMainMean + ' | ' + $noteText + ' |')
}

$mainRows = @($outRows | Where-Object { $_.InMainMean -eq 1 })
if ($mainRows.Count -gt 0) {
  $overallSuccess = Get-Mean @($mainRows | ForEach-Object { $_.EvalSuccessMean })
  $ratioValues = @($mainRows | Where-Object { -not [double]::IsNaN($_.StepRatioMean) } |
    ForEach-Object { $_.StepRatioMean })
  $overallRatio = Get-Mean $ratioValues
  $overallRatioText = '—'
  if (-not [double]::IsNaN($overallRatio)) { $overallRatioText = Format-Fixed $overallRatio 3 }
  [void]$mdLines.Add('')
  [void]$mdLines.Add('主表均值（仅 in_main_mean = 1 的 ' + $mainRows.Count +
    ' 组，组等权，不按 seed 数加权）：成功率 ' +
    (Format-Fixed ($overallSuccess * 100.0) 2) + '%，step_ratio ' + $overallRatioText + '。')
}

$csvPath = $OutCsv
if ([string]::IsNullOrWhiteSpace($csvPath)) { $csvPath = Join-Path $root 'summary.csv' }
$mdPath = $OutMd
if ([string]::IsNullOrWhiteSpace($mdPath)) { $mdPath = Join-Path $root 'summary.md' }

$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($csvPath, (($csvLines -join "`r`n") + "`r`n"), $utf8NoBom)
[System.IO.File]::WriteAllText($mdPath, (($mdLines -join "`r`n") + "`r`n"), $utf8NoBom)

foreach ($p in $problems) {
  Write-Host ('[FAIL] ' + $p) -ForegroundColor Red
}
Write-Host ('[done ] ' + $outRows.Count + ' group(s) from ' + $files.Count + ' file(s)')
Write-Host ('[output] ' + $csvPath)
Write-Host ('[output] ' + $mdPath)

if ($problems.Count -gt 0) { exit 1 }
exit 0
