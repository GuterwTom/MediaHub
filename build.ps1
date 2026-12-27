# ============================================================
# MediaHub 一键构建
# ============================================================
# 为什么要这个脚本：
#   这个项目改过 .h 之后如果只做增量编译，Qt 的 moc / 旧 obj 会新旧混编，
#   产物启动即 0xC0000005（访问冲突）。踩过两次，每次都在浪费时间排查。
#   脚本会自动比较头文件和 obj 的时间戳，需要时自动全量重编。
#
# 用法：
#   .\build.ps1            正常构建（自动判断要不要 clean）
#   .\build.ps1 -Clean     强制全量重编
#   .\build.ps1 -Test      构建后跑自检测试（快捷键 / 续播 / 坐标换算）
# ============================================================

param(
    [switch]$Clean,
    [switch]$Test
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$src = Join-Path $root 'MediaHub'
$build = Join-Path $root 'out\build\ninja-rel'
$vcvars = 'D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat'
$cmake = 'D:\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$log = Join-Path $env:TEMP 'mh_build.log'

if (-not (Test-Path $cmake)) { throw "找不到 cmake：$cmake" }
if (-not (Test-Path $vcvars)) { throw "找不到 vcvars64.bat：$vcvars" }

# 关掉正在跑的实例，否则 exe 被占用、链接会失败。
Get-Process MediaHub -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300

if (-not $Clean -and (Test-Path $build))
{
    $newestObj = Get-ChildItem $build -Recurse -Filter *.obj -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    $newestHeader = Get-ChildItem $src -Recurse -Include *.h -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1

    if ($newestObj -and $newestHeader -and $newestHeader.LastWriteTime -gt $newestObj.LastWriteTime)
    {
        Write-Host "头文件比产物新（$($newestHeader.Name)），自动全量重编，避免新旧混编崩溃。" -ForegroundColor Yellow
        $Clean = $true
    }
}

$steps = @()

# 并发数必须限死：这台机器 16 核 32 线程，Ninja 默认起 32 个 cl，
# 每个 cl 吃 1~2GB，全量重编时会撞 "C1060: 编译器的堆空间不足"。
$jobs = 6
if ($env:NUMBER_OF_PROCESSORS -and [int]$env:NUMBER_OF_PROCESSORS -le 8)
{
    $jobs = [int]$env:NUMBER_OF_PROCESSORS
}
$par = " --parallel $jobs"
if ($Clean) { $steps += '--target clean' }
$steps += $null

$cmd = 'call "' + $vcvars + '" >nul && "' + $cmake + '" --build "' + $build + '"' + $par
if ($Clean)
{
    $cmd += ' --target clean >nul 2>&1 && "' + $cmake + '" --build "' + $build + '"' + $par
}
$cmd += ' 2>&1'

Write-Host "开始构建$(if ($Clean) { '（全量）' } else { '（增量）' })..." -ForegroundColor Cyan
$start = Get-Date
cmd.exe /c $cmd > $log
$exit = $LASTEXITCODE
$elapsed = [math]::Round(((Get-Date) - $start).TotalSeconds, 1)

$errors = Select-String -Path $log -Pattern 'error C|error LNK|error MSB|FAILED' |
    Select-Object -First 30

if ($errors)
{
    Write-Host "编译失败（$elapsed s）：" -ForegroundColor Red
    $errors | ForEach-Object { Write-Host ('  ' + $_.Line) -ForegroundColor Red }
    Write-Host "完整日志：$log"
    exit 1
}

if ($exit -ne 0)
{
    Write-Host "构建返回码 $exit（$elapsed s），看日志：$log" -ForegroundColor Red
    exit $exit
}

$exe = Join-Path $build 'MediaHub\MediaHub.exe'
Write-Host "构建成功（$elapsed s）：$exe" -ForegroundColor Green

if ($Test)
{
    $tests = Join-Path $build 'MediaHub\MediaHubTests.exe'
    if (-not (Test-Path $tests))
    {
        Write-Host "没找到测试程序：$tests" -ForegroundColor Yellow
        exit 1
    }

    Write-Host "运行自检测试..." -ForegroundColor Cyan
    & $tests
    exit $LASTEXITCODE
}

exit 0
