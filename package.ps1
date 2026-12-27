# ============================================================
# MediaHub 打包（绿色版 zip + 可选 exe 安装包）
# ============================================================
# 用法：
#   .\package.ps1                       # 从 VS Release 产物打包，版本取 1.0.0
#   .\package.ps1 -Version 1.0.1        # 指定版本号
#   .\package.ps1 -Source out\build\ninja-rel\MediaHub   # 用 ninja 产物打
#   .\package.ps1 -NoZip                # 只出目录，不打 zip
#   .\package.ps1 -Installer            # 打完 zip 再编译 dist\MediaHub-<版本>-setup.exe
#
# 做的事：
#   1) 白名单复制运行时文件（dll / Qt 插件 / shaders / asr 助手 / 模型）
#   2) 补上 ASR 模型（159 MB，构建期不复制，只在打包时拷）
#   3) 剔除开发文件（.lib / .exp）
#   4) 写「使用说明.txt」
#   5) 校验必备文件清单，缺一件就报错退出
#   6) 打 zip
#   7) -Installer 时调 Inno Setup 的 ISCC.exe 编译 installer\MediaHub.iss
# ============================================================

param(
    [string]$Version = '1.0.0',
    [string]$Source = 'out\build\x64-release\MediaHub\Release',
    [switch]$NoZip,
    [switch]$Installer,
    [string]$InnoCompiler = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not [IO.Path]::IsPathRooted($Source)) { $Source = Join-Path $root $Source }

$name = "MediaHub-$Version-win64"
$dist = Join-Path $root "dist"
$dest = Join-Path $dist $name
$asrModelSrc = Join-Path $root 'models\asr\streaming-zipformer-zh-int8-2025-06-30'
# 标点模型（ct-transformer int8，72MB）：断句之后给每句补「，。？！」
$punctModelSrc = Join-Path $root 'models\punct\sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8'

Write-Host "源目录：$Source" -ForegroundColor Cyan
if (-not (Test-Path (Join-Path $Source 'MediaHub.exe'))) {
    throw "源目录里没有 MediaHub.exe：$Source（先构建 Release，或用 -Source 指定）"
}

Get-Process MediaHub -ErrorAction SilentlyContinue | Stop-Process -Force

if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
New-Item -ItemType Directory -Path $dest -Force | Out-Null

# ---- 1) 顶层 dll 与 exe（跳过 .lib/.exp）----
Get-ChildItem $Source -File | Where-Object { $_.Extension -in @('.exe', '.dll') -and $_.Name -ne 'vc_redist.x64.exe' } |
    Copy-Item -Destination $dest
Write-Host ("顶层 exe/dll：{0} 个" -f (Get-ChildItem $dest -File).Count)

# ---- 2) 运行时子目录 ----
$dirs = @('asr', 'Models', 'platforms', 'styles', 'imageformats', 'iconengines',
          'networkinformation', 'tls', 'translations', 'generic', 'shaders')
foreach ($d in $dirs) {
    $src = Join-Path $Source $d
    if (Test-Path $src) {
        Copy-Item $src -Destination $dest -Recurse -Force
    }
}

# ---- 3) 剔除开发文件 ----
Get-ChildItem $dest -Recurse -Include *.lib, *.exp, *.pdb -File | Remove-Item -Force

# ---- 4) 补 ASR 模型（构建期不拷，打包时才带上）----
$asrDest = Join-Path $dest 'Models\asr\streaming-zipformer-zh-int8-2025-06-30'
if (Test-Path $asrModelSrc) {
    if (-not (Test-Path $asrDest)) { New-Item -ItemType Directory -Path $asrDest -Force | Out-Null }
    Copy-Item (Join-Path $asrModelSrc '*') -Destination $asrDest -Force
    $mb = [math]::Round((Get-ChildItem $asrDest -File | Measure-Object Length -Sum).Sum / 1MB, 1)
    Write-Host "ASR 模型：$mb MB" -ForegroundColor Green
} else {
    Write-Warning "没找到 ASR 模型：$asrModelSrc —— 打包后「实时字幕」会提示找不到模型"
}

# ---- 4b) 补标点模型 ----
$punctDest = Join-Path $dest 'Models\punct\sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8'
if (Test-Path $punctModelSrc) {
    if (-not (Test-Path $punctDest)) { New-Item -ItemType Directory -Path $punctDest -Force | Out-Null }
    Copy-Item (Join-Path $punctModelSrc '*') -Destination $punctDest -Force
    $mb = [math]::Round((Get-ChildItem $punctDest -File | Measure-Object Length -Sum).Sum / 1MB, 1)
    Write-Host "标点模型：$mb MB" -ForegroundColor Green
} else {
    Write-Warning "没找到标点模型：$punctModelSrc —— 打包后字幕只补句号，句子中间没有逗号"
}

# ---- 5) VC 运行库（单独放，让用户自己装一次）----
$vcredist = Join-Path $Source 'vc_redist.x64.exe'
if (Test-Path $vcredist) {
    New-Item -ItemType Directory -Path (Join-Path $dest '_运行库') -Force | Out-Null
    Copy-Item $vcredist (Join-Path $dest '_运行库') -Force
}

# ---- 6) 使用说明 ----
$readme = @"
MediaHub $Version（Windows x64 绿色版）

一、第一次用
  1. 如果双击没反应或报「找不到 VCRUNTIME140.dll」，
     先运行 _运行库\vc_redist.x64.exe 装一次 VC++ 运行库（微软官方）。
  2. 双击 MediaHub.exe。

二、文件都是干什么的（别删）
  MediaHub.exe            主程序
  libmpv-2.dll            播放内核（「高画质播放」窗口）
  Qt6*.dll + platforms\ 等 界面框架，必须和 exe 放在同一级
  onnxruntime.dll / DirectML.dll    AI 推理（图片超分、AI 实时增强）
  Models\RealESRGAN_x4plus.onnx     超分模型
  Models\asr\...                    实时字幕的语音识别模型（约 160 MB）
  Models\punct\...                  实时字幕的断句/标点模型（约 72 MB，缺了只影响标点）
  asr\MediaHubAsr.exe               实时字幕的识别助手（由主程序自动拉起）
  shaders\                          Anime4K 画质增强 shader

三、数据放在哪（卸载时删掉就是真干净）
  %APPDATA%\MediaHub          浏览历史、断点续播
  %LOCALAPPDATA%\MediaHub     WebView2 的 Cookie / 登录态 / 缓存（会越来越大）
  HKCU\Software\MediaHub      设置、快捷键
  这次发出去的包是从干净状态打的，不带任何登录态和历史。

四、已知限制
  - 抖音/YouTube 这类拿不到直链、或 DRM 加密的站点，只能靠「画面增强」抓窗口实现，
    跨域 iframe 和加密视频抓不到内容，属方案固有限制。
  - 「TRT 超分」需要 RTX 显卡 + TensorRT 环境，没有会提示失败，用「画质增强」即可。
  - 「实时字幕」要走 Windows 进程环回抓音频，系统里要有正在播放声音的默认设备。
"@
Set-Content -Path (Join-Path $dest '使用说明.txt') -Value $readme -Encoding UTF8

# ---- 7) 校验 ----
$must = @('MediaHub.exe', 'libmpv-2.dll', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll',
          'onnxruntime.dll', 'platforms\qwindows.dll', 'asr\MediaHubAsr.exe',
          'Models\RealESRGAN_x4plus.onnx',
          'Models\asr\streaming-zipformer-zh-int8-2025-06-30\tokens.txt',
          'Models\punct\sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8\model.int8.onnx',
          'platforms\qwindows.dll')
$missing = @()
foreach ($m in $must) {
    if (-not (Test-Path (Join-Path $dest $m))) { $missing += $m }
}
if ($missing.Count -gt 0) {
    Write-Host "缺文件（打包不完整）：" -ForegroundColor Red
    $missing | ForEach-Object { Write-Host "  - $_" -ForegroundColor Red }
    exit 1
}
Write-Host "必备文件校验通过" -ForegroundColor Green

$files = Get-ChildItem $dest -Recurse -File
$sizeMb = [math]::Round(($files | Measure-Object Length -Sum).Sum / 1MB, 1)
Write-Host ("目录：$dest`n文件 {0} 个 / {1} MB" -f $files.Count, $sizeMb) -ForegroundColor Cyan

# ---- 8) 打 zip（优先 tar，Windows 10+ 自带；没有就退回 Compress-Archive）----
if (-not $NoZip) {
    $zip = Join-Path $dist "$name.zip"
    if (Test-Path $zip) { Remove-Item $zip -Force }
    $tar = Join-Path $env:SystemRoot 'System32\tar.exe'
    if (Test-Path $tar) {
        Push-Location $dist
        & $tar -a -c -f $zip $name
        Pop-Location
    } else {
        Compress-Archive -Path $dest -DestinationPath $zip -CompressionLevel Optimal
    }
    if (Test-Path $zip) {
        Write-Host ("zip：$zip（{0} MB）" -f [math]::Round((Get-Item $zip).Length / 1MB, 1)) -ForegroundColor Green
    }
}

# ---- 9) exe 安装包（-Installer）----
# 需要一个 Inno Setup 6/7 的 ISCC.exe。查找顺序：-InnoCompiler > PATH > 常见安装位置。
if ($Installer) {
    $cands = @()
    if ($InnoCompiler) { $cands += $InnoCompiler }
    $cands += @(
        (Join-Path $env:LOCALAPPDATA 'MediaHubBuildTools\InnoSetup\ISCC.exe'),
        'C:\Program Files (x86)\Inno Setup 6\ISCC.exe',
        'C:\Program Files\Inno Setup 6\ISCC.exe',
        'C:\Program Files (x86)\Inno Setup 7\ISCC.exe',
        'C:\Program Files\Inno Setup 7\ISCC.exe'
    )
    $iscc = $cands | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if (-not $iscc) {
        $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        if ($cmd) { $iscc = $cmd.Source }
    }
    if (-not $iscc) {
        throw "找不到 ISCC.exe（Inno Setup 编译器）。装 Inno Setup 6/7，或用 -InnoCompiler <ISCC.exe 路径> 指定。"
    }

    $iss = Join-Path $root 'installer\MediaHub.iss'
    if (-not (Test-Path $iss)) { throw "找不到安装脚本：$iss" }

    Write-Host "ISCC：$iscc" -ForegroundColor Cyan
    & $iscc "/Q" "/DMyAppVersion=$Version" $iss
    if ($LASTEXITCODE -ne 0) { throw "ISCC 编译失败（退出码 $LASTEXITCODE）" }

    $setup = Join-Path $dist "MediaHub-$Version-setup.exe"
    if (-not (Test-Path $setup)) { throw "ISCC 报成功但没找到输出：$setup" }
    Write-Host ("安装包：$setup（{0} MB）" -f [math]::Round((Get-Item $setup).Length / 1MB, 1)) -ForegroundColor Green
}

Write-Host "完成。" -ForegroundColor Green
exit 0