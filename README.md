# MediaHub

> 一句话：它长得像浏览器，用起来也像浏览器，但能把你喜欢的视频和图片变清楚。

---

# 第一部分：给普通用户

## 这是什么

MediaHub 是一个 Windows 上的桌面软件。打开它，你会看到一个和浏览器差不多的界面：有地址栏、有标签页，
输入网址就能上网，B 站、抖音、YouTube、爱奇艺这些网站都能打开，视频也照常播放。

不一样的地方在于：网站自己给的画质是固定的，而 MediaHub 可以在网站播放器之外，
再用一层更强的播放和画质增强，把画面变清楚；图片和本地视频也能用 AI 放大。

## 它能干什么

- **像浏览器一样上网看视频**：多个标签页、前进后退、地址栏、全屏（F11 或双击画面，Esc 退出）。
- **高画质播放**：看中网页里哪个视频，点一下「高画质」，它会把这段视频单独交给内置播放器，
  用显卡硬解再叠一层画质增强，开一个独立窗口播放。1080p 60 帧也能满帧。
- **AI 图片放大**：把模糊的小图放大 4 倍并补细节，一次可以拖一批进去排队处理。
- **AI 视频放大**：给本地视频逐帧放大后重新编码，声音原样保留，不会被压坏。
- **网页画面增强**：有些网站（抖音、YouTube、爱奇艺）拿不到原始视频地址，就直接抓屏幕上正在播的画面，
  增强之后盖回原来的位置，看起来还是那个播放器，但更清楚。
- **实时字幕**：高画质窗口里有个「实时字幕」开关，抓电脑正在播放的声音，实时打出中文字幕，
  句子会自己带逗号和句号，不是一长串没有停顿的字。
- **看得见进度**：看过的视频有记录，下次能接着上次的位置播；收藏、历史记录都在本地。
- **可以调**：深色主题、字幕字体字号、快捷键全部可改。

## 用了什么技术（说人话）

- **界面**：用 Qt 6 写的。这是一套做 Windows 桌面软件的老牌工具箱，微信、WPS 的某些组件也是这类技术做的。
  好处是同一个界面在缩放屏上也清楚。
- **网页**：内核是微软 Edge 的（WebView2）。所以网站认它就是一个正常的浏览器，
  你平时怎么登录、怎么看视频，它都照旧。
- **高画质播放**：用的是开源播放器 mpv（很多发烧友用它看片），加上一套叫 Anime4K 的"画质滤镜"。
  这套滤镜最初是给动画片线条优化的，跑在显卡上，一帧只要 1 到 3 毫秒，所以能边播边修，不掉帧。
- **AI 放大**：用的是 Real-ESRGAN，一个专门"把模糊变清楚"的 AI 模型。
  普通电脑用显卡算（DirectML，AMD、Intel、NVIDIA 的显卡都能用），没有能用的显卡就改用处理器算，
  慢一些但照样能出结果。
- **实时字幕**：声音识别用 sherpa-onnx（本地跑，不联网、不上传），断句之后再用一个小的标点模型
  （CT-Transformer）补上逗号句号。
- **TensorRT 超分（实验功能）**：给有 NVIDIA RTX 显卡的人用的更快的路子，需要自己装 TensorRT 环境，
  普通用户不用管它。

所有 AI 都在你自己的电脑上算，软件不联网上传你的图片、视频或声音。

## 下载与安装

到发布页下载最新版：https://github.com/GuterwTom/MediaHub/releases/latest

两个包选一个：

- **MediaHub-x.x.x-setup.exe（推荐）**：双击安装，中文向导，装完在开始菜单里，
  自带卸载；安装时可以顺手勾上"安装 VC++ 运行库"，省得以后报错。
- **MediaHub-x.x.x-win64.zip（绿色版）**：解压到任意文件夹，双击里面的 `MediaHub.exe` 就能用，
  不写注册表（配置还是会在你的用户目录里存一份）。第一次如果提示缺 `VCRUNTIME140.dll`，
  先运行压缩包里 `_运行库\vc_redist.x64.exe`。

第一次启动会打开必应首页，属于正常现象，地址栏输入你想去的网站就行。

## 我的电脑能不能用

**最低能跑**（当成浏览器用，看网页视频）

- 系统：Windows 10（1809 及以上）或 Windows 11，64 位。
- 内存：8 GB。
- 显卡：能支持 DirectX 11 的集成显卡就行（近几年的笔记本核显都满足）。
- 硬盘：装完约 500 MB，再留 1 GB 给网页缓存。
- 还需要系统里有 WebView2 运行库：Windows 11 自带；Windows 10 如果没有，
  安装包里那只 VC++ 不管这个，需要另外装微软的 WebView2 Runtime（软件打开时会提示）。

**AI 功能好用**（图片放大、视频放大、画面增强）

- 内存：16 GB 更稳。
- 显卡：支持 DirectX 12 的独立显卡，显存 4 GB 以上。
  集成显卡也能算，但实时画面增强基本跑不动（实测核显只有独显的六分之一速度）。

**全功能**（高画质满帧 + TensorRT 超分 + 进程级字幕）

- 高画质：一般独显都够；想开最高档"极清"，建议 GTX 1660 / RTX 3050 这一级。
- TensorRT 超分：需要 NVIDIA RTX 20 系以上显卡、8 GB 显存，并自己装 TensorRT 与 Python。
- 实时字幕的"只抓本软件声音"：要 Windows 10 2004 及以上，更老的系统会把电脑里其他声音也一起识别。

## 常见问题

- **双击没反应，或提示缺 VCRUNTIME140.dll**：装包里的 `_运行库\vc_redist.x64.exe`，然后重开。
- **网页能打开但视频黑屏/卡**：多半是缺 WebView2 运行库，或显卡驱动太旧，更新驱动再试。
- **点了「画面增强」没变化**：先看右键菜单里的显示方式（原位 1:1 / 放大 1.5 倍 / 铺满网页区域），
  再确认页面里的视频是网页自己播的（有些站点把视频藏在别处，抓不到）。
- **抖音、YouTube 这类站点「高画质」点了没反应**：这些站点拿不到原始视频地址（有的还加密），
  这种情况用「画面增强」按钮，不要用「高画质」。
- **字幕一个字都不出**：确认电脑正在出声、默认播放设备没被禁用；字幕抓的是"正在播放的声音"，
  静音或没在播就不会有字。另外它识别中文为主。
- **高画质窗口一闪就关**：换一个画质档位再试，或更新显卡驱动；老显卡可能建不起某些输出方式。
- **卸载后还有残留**：浏览历史在 `%APPDATA%\MediaHub`，网页缓存和登录状态在 `%LOCALAPPDATA%\MediaHub`，
  设置和快捷键在注册表 `HKCU\Software\MediaHub`。卸载时会问要不要一起删；选"否"就会留着。

## 现在还没有的功能

直播中心的关注列表、开播提醒、弹幕、录制，以及下载、播放列表，都还没做。
侧栏里的「直播」目前只是用来打开直播页面播放。

---

# 第二部分：给开发者

> 本文档面向接手开发者：按顺序读下去即可独立完成配置、编译、测试。

---

## 1. 当前实现状态

| 功能 | 状态 |
| --- | --- |
| Qt 6 桌面外壳、明暗主题、左侧导航 | 已完成 |
| WebView2 网页浏览、前进 / 后退 / 刷新 / 地址栏 | 已完成 |
| 网页媒体类型检测（普通页 / 视频 / 直播） | 已完成（轮询式，见 §8） |
| AI 图片 4 倍超分辨率（分块） | 已完成 |
| ONNX Runtime **CPU** 推理 | 已完成 |
| ONNX Runtime **DirectML** GPU 推理 | 已完成，实测 RTX 5060 |
| GPU 自动选卡 + 初始化失败回退 CPU | 已完成 |
| GPU 会话创建失败二级回退 CPU | 已完成 |
| GPU 环境损坏（DLL 缺失/损坏）不崩溃 | 已完成（延迟加载） |
| AI 图片增强页（拖拽 + 点选、队列、进度、取消） | 已完成 |
| 多标签浏览（新建 / 切换 / 关闭 / 独立状态） | 已完成 |
| 网页内新窗口请求 → 应用内新标签页 | 已完成 |
| 真正的视频全屏（F11 / Esc / 网页全屏按钮） | 已完成 |
| 网页区域可拖动调整高度 | 已完成 |
| 主窗口自由缩放（含高 DPI 缩放屏） | 已完成 |
| AI 模型注册表（动画 / 通用，自动选型 + 手动指定） | 已完成 |
| 离线视频增强（FFmpeg 管道、音轨保留、进度、取消） | 已完成 |
| 实时视频增强（网页取帧 → 增强 → 叠加回播放器） | 已完成（可用，见 §5.3） |
| **高画质播放（libmpv + Anime4K，单独给某个视频开）** | 已完成（见 §5.4、§5.5） |
| 视频中心 / 播放记录 / 续播 | 已完成 |
| 收藏 / 历史记录 | 已完成（本地 JSON） |

### 实测性能（本机 RTX 5060 Laptop + Ryzen 9 8945HX，Release）

以 400×300 → 1600×1200 的图片为例：

| 后端 | 耗时 | 倍数 |
| --- | --- | --- |
| CPU（`ONNX Runtime CPU`） | 约 33 s | 1× |
| GPU（`ONNX Runtime DirectML`） | 约 5 s | 约 6.6× |

- **CPU / GPU 输出一致性：PSNR 84.95 dB，最大单像素差 1**（门槛建议 40 dB）。
- DirectML 在 RTX 5060 上稳定 **3.1 MPix/s**（按输出像素计，x4plus 模型），且 ORT verbose 日志确认
  `All nodes placed on [DmlExecutionProvider]`，无算子回落到 CPU。
- 分块尺寸**不是**性能旋钮（tile 减半，耗时约 1/4，但块数是 4 倍，总耗时基本持平），
  它只用于控制峰值显存。

#### 模型吞吐对比（同一台机器，DirectML）

| 模型 | 体积 | 吞吐（按输出像素） | 相对速度 |
| --- | --- | --- | --- |
| `RealESRGAN_x4plus.onnx` | 63.9 MB | 约 3.1 MPix/s | 1× |
| `RealESRGAN_x2plus.onnx` | 64.0 MB | 约 0.8 MPix/s | 约 0.26× |
| `RealESR-AnimeVideo-v3_x4.onnx` | 2.5 MB | 约 14.6 MPix/s | **约 4.7×** |

> x2plus 输出像素只有 x4plus 的 1/4，但网络深度相同，**按输出像素算反而更慢**，
> 只在明确需要 2 倍输出、且不在乎速度时选用。

#### 离线视频增强（实跑数据）

| 源分辨率 | 输出 | 每帧耗时 | 速度 |
| --- | --- | --- | --- |
| 640×360 | 2560×1440 | 约 174 ms | 5.96 fps |
| 1280×720（4x 原样） | 5120×2880 | 约 683 ms | 1.46 fps |

- 720p 用 4x 模型会变成 5120×2880，文件巨大且收益有限。
  界面上的「输出高度上限」会再做一次 ffmpeg 缩放，默认 1440 px，
  720p 视频因此输出 2560×1440。
- 音轨用 `-c:a copy` 原样保留，不重编码。
- **测速必须跑够帧数**：只跑 8 帧时模型加载时间会被算进平均帧耗时，得出虚高的 fps。

#### 实时增强（本机实测，640×360 输入 → 2560×1440 输出）

| 模型 | 每帧耗时 | 实际帧率 | 结论 |
| --- | --- | --- | --- |
| AnimeVideo v3（4x） | 约 207–246 ms | 约 4.2 fps | 实时默认模型 |
| RealESRGAN x2plus（2x） | 约 1170–1300 ms | 约 0.8–0.9 fps | 网络是完整 RRDB，实时不可用 |
| RealESRGAN x4plus（4x） | 约 2400 ms | 约 0.4 fps | 只适合单张图片 / 离线 |

- 取帧端目标 15 fps，实测请求 150 帧收到 149 帧、解码平均约 36 ms；
  增强端只有约 4.2 fps，其余帧走「单槽位覆盖」主动丢弃，避免延迟越积越大。
- 同一输入下把「输出高度上限」从 1440 降到 720，每帧仍是约 207 ms：
  **4x 模型的算力由输入分辨率决定**，改输出上限只省最后一步缩放，不是提速手段。
- 输入分辨率才是唯一的提速杠杆，但画质代价很大（本机实测 v3）：

  | 输入 | 输出 | 每帧耗时 | 帧率 |
  | --- | --- | --- | --- |
  | 640×360 | 2560×1440 | 207 ms | 4.8 fps |
  | 426×240 | 1704×960 | 138 ms | 7.2 fps |
  | 213×120 | 852×480 | 42 ms | 23.7 fps |

  要到 24 fps 得把输入压到 120p，1080p 源等于先毁掉画质再放大，
  所以 **ONNX 逐帧推理在「实时」场景不成立**，实时路线要换成 shader（Anime4K / ArtCNN）
  或内嵌 libmpv 走 mpv 的 `glsl-shaders`；图片与本地视频增强继续用 ONNX。
- 所以「实时」目前是**低延迟追帧**，不是满帧率增强：画面会跟着播放走，但帧率低于原视频。
- **统计口径**：面板上的「请求 / 收到」用真实经过时间计算，收到帧按页面回传的 `seq` 去重，
  重复回包会单独计数（「重复回包 N 帧已丢弃」）。旧版本在反复启停后会残留事件监听器，
  导致一次回包多帧、帧率显示虚高（例如 42 fps），该问题已修复。
- 叠加层默认覆盖整个 video 元素；鼠标移到视频底部控制条那一带时会自动隐藏叠加层，
  让原生进度条 / 播放键露出来，移开后再恢复增强画面。

#### 高画质播放（libmpv + Anime4K shader，本机实测）

同一台机器，窗口 1280×720，`vo=gpu-next`（libplacebo）+ `hwdec=d3d11va`：

| 测试片源 | 源分辨率 | 帧率 | Anime4K 档位 | 丢帧 | 结论 |
| --- | --- | --- | --- | --- | --- |
| 本地 mp4（`probe_src.mp4`） | 1280×720 | 30 fps | VL（4 条 shader） | 1 帧 | 满帧，shader 不掉帧 |
| 在线 mp4（`vjs.zencdn.net/v/oceans.mp4`） | 960×400 | 24 fps | M（4 条 shader） | 0 帧 | HTTPS 直链直接播 |
| 在线 HLS（`test-streams.mux.dev` 1080p60） | 1920×1080 | 60 fps | VL（4 条 shader） | 0–1 帧 | **1080p60 + VL 也满帧** |

- 对照：ONNX 逐帧增强 1080p 是 200–2400 ms/帧（0.4–4 fps），而 shader 路线是
  **GPU 每帧 1–3 ms**，1080p60 仍有余量。这就是实时增强改走 libmpv 的原因。
- 切换档位是热生效：`change-list glsl-shaders clr` 之后重新 append，
  统计栏的「shader N 条」和日志里的 `mpv glsl-shaders = ...` 可直接核对。

#### 核显对比

| 设备 | 吞吐（v3 模型） | 相对 RTX 5060 |
| --- | --- | --- |
| RTX 5060 Laptop | 约 14.6 MPix/s | 1× |
| AMD Radeon 610M（核显） | 约 2.2 MPix/s | 约 6.5× 慢 |

- 核显跑不动实时增强，但离线处理可用（较慢）。

---

## 2. 环境要求

| 组件 | 版本 / 路径（本机实测） |
| --- | --- |
| Windows | 10 / 11 x64 |
| Visual Studio | 2026（18.10+），含 MSVC x64 工具集与 Windows SDK 10.0.26100 |
| Qt | 6.12.0 msvc2022_64，本机 `D:\QTcreator\6.12.0\msvc2022_64` |
| CMake | VS 自带 4.3.1-msvc1（推荐）或系统 4.5.0 |
| WebView2 Runtime | 已安装即可（本机 158.0.4370.45） |
| 显卡驱动 | 支持 DirectX 12（DirectML 要求） |
| FFmpeg | 只有离线视频增强需要，BtbN GPL 版，见 §3.4 |

> **生成器选择（本机实测结论）**
>
> - **Visual Studio 生成器**：用 VS 里直接打开文件夹即可。但若 VS 安装注册信息丢失
>   （`vswhere` 返回空、`HKLM\SOFTWARE\Microsoft\VisualStudio\SxS\VS7` 消失），
>   CMake 会报 `could not find specified instance of Visual Studio`。
> - **Ninja 生成器**：用 **VS 自带的 CMake 4.3.1-msvc1** 完全正常；
>   但用系统 **CMake 4.5.0** 配 Ninja，在编译器 ABI 探测阶段会永久挂死
>   （`Detecting CXX compiler ABI info - failed` 后无子进程、CPU 接近 0），与项目代码无关。
> - 结论：Ninja 不是不能用，是 **CMake 4.5.0 的问题**。本仓库当前用
>   VS 自带 CMake + Ninja 构建到 `out/build/ninja-rel/`。

---

## 3. 第三方依赖

所有依赖都在 `third_party/` 下，请**按下面的确切来源重新获取**，不要从别处拷贝混用版本。

### 3.1 ONNX Runtime（DirectML 版）

| 项目 | 值 |
| --- | --- |
| 包 | `Microsoft.ML.OnnxRuntime.DirectML` |
| 版本 | **1.24.4** |
| 来源 | https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime.DirectML/1.24.4 |
| `onnxruntime.dll` 文件版本 | `1.24.20260316.9.2d92497`（17,328,152 字节） |
| `onnxruntime_providers_shared.dll` | 22,040 字节 |
| `DirectML.dll` 文件版本 | `1.15.4+241025-1615.1.dml-1.15.fac7597`（18,527,776 字节） |

解包后把这三样放进：

```
third_party/onnxruntime/
├── include/            <- 包内 build/native/include/*（含 dml_provider_factory.h）
├── lib/onnxruntime.lib <- 包内 runtimes/win-x64/native/onnxruntime.lib
└── bin/
    ├── onnxruntime.dll
    ├── onnxruntime_providers_shared.dll
    └── DirectML.dll
```

> **为什么必须是 DirectML 包？**
> 原来的包是 CPU/Azure 版本（带 `onnxruntime_providers_azure.lib`，没有
> `dml_provider_factory.h`），无法做 DirectML。
> `Microsoft.ML.OnnxRuntime.DirectML` 最后一个版本就是 **1.24.4**，没有 1.25+。
> 因此 GPU 与 CPU 用的是同一份 1.24.4 二进制 —— 不会出现两个 ORT 版本共存在一个进程里的问题。
>
> **为什么不直接用系统的 `C:\Windows\System32\DirectML.dll`？**
> 系统版本是 1.15.6，与 ORT 1.24.4 官方搭配的 1.15.4 有出入。部署包自带的 1.15.4 更可控，
> CMake 会把它拷到 exe 旁边，运行时优先加载同目录那份。

### 3.2 WebView2 SDK

- 版本 **1.0.4258.31**
- 来源：https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.4258.31
- 放到 `third_party/WebView2`，构建需要：
  - `build/native/include`
  - `build/native/x64/WebView2LoaderStatic.lib`

### 3.3 AI 模型

#### 通用模型：`RealESRGAN_x4plus.onnx`

- 位置：`MediaHub/Enhancement/Models/RealESRGAN_x4plus.onnx`（63.9 MB）
- 结构：标准 ONNX 域（opset 17），输入 `[batch, 3, height, width]`、输出
  `[batch, 3, height*4, width*4]`，**宽高是动态维**。
- 算子分布：Conv 351 / LeakyRelu 279 / Concat 276 / Constant 94 / Add 93 / Mul 92 / Resize 2。
- 无 `com.microsoft` 自定义算子。
- 适合：实拍、风景、文字。画质最强但最慢（约 3.1 MPix/s）。

#### 动画模型：`RealESR-AnimeVideo-v3_x4.onnx`

- 位置：`MediaHub/Enhancement/Models/RealESR-AnimeVideo-v3_x4.onnx`（2.5 MB）
- 来源：`https://huggingface.co/tidus2102/Real-ESRGAN/resolve/main/RealESR-AnimeVideo-v3_x4.onnx`
- 同样是 4 倍、动态宽高，体积只有通用模型 1/25，速度快约 4.7 倍。
- 适合：动漫、插画、线条为主的画面（边缘干净、无振铃）。

#### 2 倍通用模型：`RealESRGAN_x2plus.onnx`

- 位置：`MediaHub/Enhancement/Models/RealESRGAN_x2plus.onnx`（64.0 MB）
- 2026-12-17 已补齐，`EnhancementEngine` 的 32×32 实跑探测返回 64×64，判定 2 倍正确。
- 速度约 0.8 MPix/s（DirectML），实时页仍默认 AnimeVideo v3；
  图片页只列 4 倍模型（输出名固定 `_4x`），所以 x2 只出现在「AI 超分预览」的下拉里。

> **许可证待确认。** Real-ESRGAN 原始仓库为 BSD-3-Clause，但这两个 ONNX 权重文件的
> 导出者与再分发许可需要在使用/分发前核实。若要对外分发安装包，请在此处补上
> 模型来源 URL、导出脚本与许可证。

#### 通用轻量模型：`realesr-general-x4v3.onnx`（2026-12-19 新增）

- 位置：`MediaHub/Enhancement/Models/realesr-general-x4v3.onnx`（4.6 MB）
- 来源：`https://hf-mirror.com/vlad-grig/realesr-general-x4v3-onnx/resolve/main/onnx/model.onnx`
- 结构：SRVGGNetCompact，4 倍、动态宽高，权重与官方 `realesr-general-x4v3` 一致。
- 实测（RTX 5060 Laptop、192 px 分块、DirectML）：**11 ms/块**，
  比 x4plus（约 44 ms/块）快约 4 倍，比 AnimeVideo v3（约 15 ms/块）还略快。
- 适合：**实拍 / 游戏 / 番剧的实时增强**。这是目前"通用 + 实时"的最佳折中。
- 在注册表里 `intendedFor = Unknown`（通用），刻意不让自动选型优先选它，
  避免把图片/离线增强的画质降级；它只作为手动选项存在。

#### 动画高画质模型：`realesrgan-anime6b-x4.onnx`（2026-12-19 新增）

- 位置：`MediaHub/Enhancement/Models/realesrgan-anime6b-x4.onnx`（17.5 MB）
- 来源：`https://hf-mirror.com/RekluzLabs/realesrgan_anime6b.onnx/resolve/main/realesrgan_anime6b.onnx`
- 结构：RRDB ×6（官方 `RealESRGAN_x4plus_anime_6B`），4 倍、动态宽高。
- 实测量化：**47 ms/块**，约为 AnimeVideo v3 的 3 倍、x4plus 的 1.1 倍左右耗时。
- 适合：动画的离线处理或定格画面 —— 线条更锐、色块更干净，但实时帧率会明显下降。

#### 现在一共 5 个模型

| id | 文件 | 倍数 | 内容类型 | 相对速度 | 适合 |
| --- | --- | --- | --- | --- | --- |
| `realesr-animevideov3-x4` | 2.4 MB | 4x | 动画 | 4.7 | 实时默认（番剧） |
| `realesr-general-x4v3` | 4.6 MB | 4x | 通用 | 3.9 | **实时首选（实拍/游戏）** |
| `realesrgan-anime6b-x4` | 17.5 MB | 4x | 动画 | 1.9 | 动画离线/画质优先 |
| `realesrgan-x2plus` | 64.0 MB | 2x | 实拍 | 1.0 | 1080p→4K 省算力 |
| `realesrgan-x4plus` | 63.9 MB | 4x | 实拍 | 1.0 | 画质上限，离线 |

> 相对速度以 x4plus 为 1.0，数字来自本机 192 px 分块实测，换卡会变但不影响排序。


#### 模型选型逻辑

程序用 `ModelCatalog` 做两级选择：

1. **自动模式**：先对第一张图/第一帧做内容分类（动画 vs 实拍），再按内容挑最快的合适模型。
2. **手动模式**：用户在下拉框里指定，找不到文件时回退到自动。

> 分类器**宁可判成实拍**。通用模型用在动漫上只是略微平淡，反过来动漫模型会把实拍的
> 纹理洗掉、看起来“塑料”。

### 3.4 FFmpeg（仅离线视频增强需要）

| 项目 | 值 |
| --- | --- |
| 版本 | `ffmpeg-master-latest-win64-gpl`（本机实测 `N-129635-g8f9c584491-20261207`） |
| 来源 | https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip |
| 需要的文件 | `bin/ffmpeg.exe`、`bin/ffprobe.exe`、`LICENSE.txt` |
| 放置位置 | `third_party/ffmpeg/`（或程序目录，见 §8） |

> 用的是 **GPL 版**（因为 `libx264` 是 GPL）。自用、内部或小范围分发没问题；
> 若要闭源商用，需换成 LGPL 版并改编码器（例如使用硬件编码器或 `libvpx`）。

### 3.5 libmpv 与 Anime4K shader（高画质播放需要）

| 项目 | 值 |
| --- | --- |
| libmpv DLL | `libmpv-2.dll`（约 36.7 MB，client API 2.5），取自 `D:\动漫共和国概念版\libmpv-2.dll` |
| DLL 放置位置 | `third_party/mpv/libmpv-2.dll`，构建时自动复制到 exe 同级 |
| shader | Anime4K v4.0 GLSL，8 个文件 + `ANIME4K_LICENSE.txt` |
| shader 放置位置 | `assets/shaders/anime4k/`，构建时复制到 `<out>/shaders/anime4k/` |
| 授权 | Anime4K 为 MIT，mpv 为 LGPL/GPL，随包保留许可证即可 |

- **不链接 import lib、不用 mpv SDK 头文件**：`Player/MpvPlayer.cpp` 运行时
  `LoadLibrary` + `GetProcAddress` 绑定 10 个导出函数（`mpv_create` / `initialize` /
  `set_option_string` / `get_property_string` / `command` / `wait_event` /
  `terminate_destroy` / `free` / `client_api_version` / `error_string`）。
  DLL 缺失或导出不全时只报错，不会让程序起不来。
- DLL 查找顺序：`MEDIAHUB_MPV_DLL` 环境变量 → exe 同级 → `exe/mpv` →
  向上 6 级目录里的 `third_party/mpv`。
- 换 mpv 版本时注意：**这个构建里没有 `direct3d` VO**（`Video output direct3d not found`），
  VO 回退链的第三档实际上打不开，只是因为前两档都能用，平时看不出来。

---

## 4. 构建

### 4.1 路径配置

根 `CMakeLists.txt` **不写死任何绝对路径**。它按以下优先级解析 Qt 路径：

1. 命令行 `-D MEDIAHUB_QT_ROOT=...` / VS 的 CMake 设置里填的变量
2. 仓库根目录下的 `developer.paths.cmake`（个人配置，已在 `.gitignore` 中）
3. 环境变量 `MEDIAHUB_QT_ROOT`
4. 常见安装位置自动探测

全部找不到时，配置阶段会给出带三种解决方式的 `FATAL_ERROR`。

```cmake
# developer.paths.cmake 示例（放在仓库根目录）
set(MEDIAHUB_QT_ROOT "D:/QTcreator/6.12.0/msvc2022_64")
```

> **这里的 `set` 千万不要加 `CACHE` 关键字。**
> 根 `CMakeLists.txt` 用普通变量读取该文件，最后统一 `FORCE` 写回 cache。
> 如果你在这个文件里写 `set(... CACHE ...)`，一旦缓存中已有同名变量（哪怕是空值），
> 你的设置就会被静默忽略 —— 表现为 `find_package(Qt6)` 报
> `Could not find a package configuration file provided by "Qt6"`，
> 即使路径明明是对的。

可选变量：`MEDIAHUB_QT_BIN`（windeployqt 所在目录）、`MEDIAHUB_NINJA`、
`MEDIAHUB_MSVC_COMPILER`。

### 4.1.1 在 Visual Studio 里构建

1. 关闭 VS。
2. **删除旧的构建目录** `out/build/*`（换生成器后残留的缓存会导致各种诡异错误，
   尤其是目录里同时有 `build.ninja` 和 VS 缓存时）。
3. VS →「打开本地文件夹」→ 选仓库根目录 `D:\vs project\MediaHub`。
4. VS 自动读取 `CMakePresets.json`，在配置下拉框里选 **`x64-release`**（或 `x64-debug`）。
5. **不要选 `*-ninja` 预设**，理由见 §2。
6. 配置输出里应能看到一行：
   ```
   -- MediaHub: CMAKE_PREFIX_PATH = D:/QTcreator/6.12.0/msvc2022_64
   ```
   没有这行说明 Qt 路径没被解析到，按 §4.1 补 `developer.paths.cmake`。

> `Could NOT find WrapVulkanHeaders` 是 Qt 的可选依赖，可以忽略。

### 4.2 配置与编译

**首选：仓库根的 `build.ps1`**（会自己判断要不要全量重编、自动收错误、可选跑测试）：

```powershell
.\build.ps1           # 增量；检测到 .h 比 .obj 新时自动全量重编
.\build.ps1 -Clean    # 强制全量
.\build.ps1 -Test     # 构建后跑 MediaHubTests（快捷键 / 续播 / 坐标换算）
```

> 为什么要自动判断：改过 `.h` 只做增量编译时，moc 与旧 obj 会新旧混编，
> 产物启动即 `0xC0000005`。已经踩过两次，所以把判断写进脚本。

**手工：Ninja + VS 自带 CMake。** 本机 VS 装在 `D:\Visual Studio`：

```powershell
# 必须在 vcvars64 环境里跑，否则 MSVC 找不到标准库头文件（会报找不到 <cstddef>）
cmd.exe /c 'call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul && "D:\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build "D:\vs project\MediaHub\out\build\ninja-rel" 2>&1'
```

首次配置（`out\build\ninja-rel` 不存在时）：

```powershell
cmd.exe /c 'call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul && "D:\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" -S "D:\vs project\MediaHub" -B "D:\vs project\MediaHub\out\build\ninja-rel" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="D:/QTcreator/6.12.0/msvc2022_64"'
```

**备选：Visual Studio 生成器**（VS 打开文件夹，选 `x64-release` 预设即可；
`vcvars64.bat` 路径同样按本机 VS 安装位置替换）：

```powershell
cmd.exe /c 'call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" && cmake -S . -B out\build\x64-debug -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH="D:/QTcreator/6.12.0/msvc2022_64"'
cmd.exe /c 'call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" && cmake --build out\build\x64-debug --config Release --target MediaHub'
```

> 系统 `C:\Program Files\CMake`（4.5.x）配 Ninja 会在 ABI 探测阶段挂死，**不要用**。
> 构建前如果上一版程序还开着，先关掉，否则链接阶段 exe 被占用会失败。

### 4.3 产物

```
out/build/ninja-rel/MediaHub/          （Ninja 主力，单配置）
out/build/x64-debug/MediaHub/Release/  （VS 生成器）
├── MediaHub.exe               主程序
├── MediaHubImageTest.exe      命令行增强测试程序
├── MediaHubVideoTest.exe      离线视频增强测试程序
├── onnxruntime.dll
├── onnxruntime_providers_shared.dll
├── DirectML.dll
├── Models/                    五个模型：x4plus / x2plus / AnimeVideo v3 / General v3 / Anime 6B
└── Qt6*.dll / plugins/        （windeployqt 部署）
```

CMake 的 `MediaHub_deploy_runtime(<target>)` 函数负责拷贝 ORT 三件套与模型，
主程序与测试程序共用。

> **注意**：`windeployqt` 是在 POST_BUILD 步骤调用的。如果它失败（例如在没有正常
> 控制台子进程权限的环境里报 `Unable to query qtpaths`），**后续的 `copy` 命令仍会执行**，
> 报错文本会把所有命令行都回显出来，容易误判成拷贝失败。可手动运行：
> `windeployqt.exe --release --no-translations <exe>`。

### 4.4 应用图标（exe / 任务栏 / 侧栏）

图标三层都来自同一套素材，仓库里只保留一份 PNG 与一个多尺寸 ICO：

| 用途 | 来源 | 装配位置 |
| --- | --- | --- |
| exe 文件图标、资源管理器、快捷方式 | `assets/icon/mediahub.ico`（16–256 共 7 档） | `MediaHub/app.rc` 的 `IDI_ICON1 ICON` |
| 任务栏、Alt+Tab、窗口标题栏 | `:/icons/mediahub.png`（256） | `main.cpp` 的 `QApplication::setWindowIcon` |
| 侧栏左上角品牌图标（40×40） | `:/icons/mediahub.png` | `Mainwindow.cpp` 的 `BrandIcon` 标签 |

关键点：

- **exe 图标走 .rc，不走 Qt 资源**。`app.rc` 同时带 VERSIONINFO
  （`FileDescription = MediaHub - Video & Live Center`、`FileVersion 1.0.0.0`，
  语言块 `080404b0`），必须是**纯 ASCII、无 BOM**。
- **Qt 图标走 .qrc**。`resources.qrc` 把 `icon_256/48/32.png` 以
  `mediahub.png`、`mediahub_48.png`、`mediahub_32.png` 三个别名放进前缀 `/icons`。
- CMake 里要有 `enable_language(RC)`（工程只声明了 `LANGUAGES CXX`），并且必须
  `set(CMAKE_AUTORCC ON)`——**否则 `resources.qrc` 会被静默忽略，`QIcon` 拿到空图**，
  界面上表现为侧栏那块是空白（本次踩过）。`shell32` 已加入链接库，供
  `SetCurrentProcessExplicitAppUserModelID` 使用。
- `main.cpp` 里把 AppUserModelID 设成 `MediaHub.VideoLiveCenter.1`，
  任务栏才会按本程序自己的图标分组，而不是漂到宿主进程的图标上。
- **改图标后必须让 `app.rc` 的 mtime 更新**（`(Get-Item app.rc).LastWriteTime = Get-Date`），
  否则 ninja/MSBuild 认为 `.res` 没变，链接出来的还是旧图标。

重新生成素材（源图 1254×1254、圆角外带黑底，先抠成透明再缩）：

```powershell
$ff = "D:\vs project\MediaHub\third_party\ffmpeg\ffmpeg.exe"
# 1) 圆角外用洪泛填充把黑底置为透明 → assets/icon/icon_blue_src.png
# 2) 导出多尺寸
foreach ($s in 256,128,64,48,32,24,16) {
  & $ff -y -i assets\icon\icon_blue_src.png -vf "scale=${s}:${s}:flags=lanczos" assets\icon\icon_$s.png
}
# 3) 按 ICONDIR 头 + PNG 数据条目打包成 assets/icon/mediahub.ico
```

ICO 用的是「PNG 压缩条目」写法（Vista 之后支持），7 档合计约 130 KB。

---

## 5. 运行

```powershell
cd "D:\vs project\MediaHub\out\build\ninja-rel\MediaHub"
.\MediaHub.exe
```

> 若用 Visual Studio 生成器构建，路径是 `out\build\x64-release\MediaHub\Release\`。

### 5.1 AI 图片增强

左侧导航 → **AI 图片**：

1. 把图片拖到左侧预览区，或点右侧「选择图片…」多选。
2. 按需选择「自动（按画面内容判断）」或「手动指定」模型。
3. 点「开始增强」（不会自动开始）。
4. 成品保存在**原图所在文件夹**，文件名固定追加 `_4x`、扩展名 `.png`。
   例：`photo.jpg` → `photo_4x.png`。页面右上角与底部日志都会写明这一点。
5. 底部「输出信息」分别显示：原始分辨率、AI 输出分辨率、增强模型、推理后端。
6. 处理中可「取消」；批量任务逐张排队。

命令行测试程序：

```
MediaHubImageTest.exe <input> <output> [--device cpu|gpu|auto] [--tile N] [--overlap N]
                      [--model 文件名] [--scale N] [--gpu-index N|list]
                      [--auto-model anime|live|detect] [--list-models]
```

### 5.2 AI 视频增强（离线）

1. 左侧导航进「AI 视频」。
2. 点「选择视频…」，或直接把视频文件拖进窗口（会自动跳到本页）。
3. 选好后会显示源信息、预计输出尺寸和保存路径。
4. 按需调整「模型 / 推理设备 / 输出高度上限」。
5. 点「开始增强」。进度条实时显示已处理帧数、平均每帧耗时和预计剩余时间。
6. 「取消」会立即停止，并删除未完成的输出文件。

成品保存在**原视频所在文件夹**，文件名追加倍数后缀：

```
D:\videos\movie.mp4  →  D:\videos\movie_4x.mp4
```

> **输出高度上限**默认 1440 px。4x 模型会把 720p 变成 5120×2880，
> 文件巨大且收益有限，所以超过上限时会再用 ffmpeg 缩放一次（默认 Lanczos）。
> 填 0 表示不限制，按模型倍数原样输出。

命令行测试程序：

```
MediaHubVideoTest.exe --check
MediaHubVideoTest.exe --probe <video>
MediaHubVideoTest.exe <input> <output> [--model 文件名] [--device cpu|gpu|auto]
                      [--tile N] [--overlap N] [--crf N] [--preset X] [--max-frames N]
```

### 5.3 AI 超分预览（实验）

> 这页**只做模型效果预览**：增强结果留在页面里的预览框，不会改动正在播放的画面。
> 看片要用「✦ 画面增强」（着色器，实时 30/60fps）；要真超分就导出后走 §5.2 的离线增强。
> 名字以前叫「AI 超分预览」，和新功能容易混，2026-12-20 改成了现在的名字。

1. 在**首页**打开一个视频网页并让它开始播放（本地文件、B 站这类 `<video>` 播放器都可以；
   画布取帧没有被跨域污染才行）。
2. 左侧导航进「AI 超分预览」。参数含义：

   | 参数 | 说明 |
   | --- | --- |
   | 模型 | 只列出**磁盘上真实存在**的模型，现在共 5 个（见 §3.3 的对照表），每个都带「内容类型 + 相对速度 + 实测每块耗时」提示 |
   | 推理设备 | 自动（有独显就用独显）或仅 CPU |
   | 取帧 fps | 从网页 canvas 抓帧的频率，默认 15 |
   | 输入高度上限 | **最重要的性能开关**：先把画面缩到这个高度再送模型，默认 360 |
   | 输出高度上限 | 增强结果再缩到这个高度，默认 1440；0 表示不限制 |

3. 点「开始增强」。预览区显示增强帧，标签行给出
   `输出 W×H · 输入 w×h · 本帧 N ms`，状态行给出取帧/增强/丢帧统计。
4. 点「停止」结束。离开「首页」和这一页去其他页面会自动停止增强
   （`Mainwindow.cpp` 里的页面切换逻辑）。

> 实时与离线是两条独立管线：离线保证一帧不丢，实时用「单槽位覆盖」主动丢帧。
> 默认 v3 在 640×360 输入下约 4.2 fps（每帧约 207–246 ms），属于低延迟追帧，不是满帧率增强。
> 所以它能用来"看看这个模型在这段画面上值不值得开"，但不适合看片。

### 5.4 高画质播放（libmpv）

这是「像浏览器一样，挑一个视频单独用更高的画质播」的入口。网页播放器不动，
需要更好画质时把**这一个**视频交给内嵌 mpv，在独立窗口里用 GPU 硬解 + Anime4K shader 播。

怎么用：

1. 在首页把视频页面播起来（或直接访问 mp4 / m3u8 直链）。
2. 点工具栏的「⛶ 高画质」。程序会从当前页面取第一个 `<video>` 的 `currentSrc`
   连同页面地址（当 Referer）一起交给 mpv。
3. 弹出的「高画质播放」窗口按网页播放器重排了一次：
   - **片源栏是窗口的一部分**，钉在顶部（地址 + 打开文件 + 标题），不再浮在画面上；
   - 视频区紧接在片源栏下方，其余空间全部给画面；
   - **进度条 / 播放控制 / 音量 / 画质增强 / 全屏是浮在画面内部的圆角半透明条**
     （`rgba(10,12,18,110)`，约 43% 不透明，下面播什么都能透出来），
     鼠标 3 秒不动自动收起（此时鼠标在浮层上不算"不动"，不会刚移上去就隐藏），
     动一下鼠标或点画面立刻回来。
4. 画质增强下拉有 7 档：`关闭`、`真人实拍（锐化 + 去色带）`、`Anime4K 轻量 S / 标准 M / 极清 VL`、
   `Anime4K 只放大 M`、`Anime4K 只修线条 M`。
   **默认是「真人实拍：锐化 + 去色带」** —— 网页内容以实拍为主，Anime4K 用在这类画面上
   肉眼几乎看不出差别，容易让人以为"增强没生效"；看番时手动切 Anime4K 档即可。
   这一档的参数是 `scale=ewa_lanczossharp`、`cscale=ewa_lanczossharp`、`dscale=mitchell`、
   `deband=yes`（2 次迭代 / 阈值 48）、`sharpen=1.0`、`correct-downscaling=yes`。
5. **底栏有「对比原画」按钮**：点一下立刻切到「关闭增强」，再点一下切回来。
   帧内容完全不动，只换渲染管线，所以这是判断"到底有没有增强"最可靠的办法。
   用 mpv 自己的 `screenshot-to-file`（`window` 模式）抓同一帧做过量化对比，
   见 §5.4 末尾的实测表。
5. 鼠标操作和 B 站网页一致：**点一下视频 = 播放/暂停，双击 = 真全屏**；
   浮层右下角的「全屏」按钮和 `F` 键也是同一个入口。
   全屏是 `showFullScreen()` 真全屏（连片源栏一起收起，只留自动收起的控制条），
   `Esc` 退出。旧版只是把窗口拉大、整套 UI 一起放大，这次改掉了。
6. 键盘：`空格` 播放/暂停、`←` `→` 后退/前进 5 秒、`↑` `↓` 调音量、`F` 全屏、`Esc` 退出全屏。
   地址栏有焦点时按键优先给输入框，播起来之后焦点会自动移到视频区。
7. 点底栏「详情」才展开统计与日志（默认收起，不挡画面）：
   `分辨率 · fps · 解码方式 · 像素格式 · 丢帧 · VO · 视频格式 · 音轨 · shader 条数`。

实现要点（改代码前必读）：

- **不用 render API，用 `--wid` 嵌入**：把 `MpvVideoHost`（`WA_NativeWindow`）的 HWND
  交给 mpv，mpv 自己开子窗口渲染。这样硬解、libplacebo 色彩管理、`glsl-shaders`
  全部走 mpv 原生管线，不需要自己维护 GL/D3D 上下文，也不会和 Qt 合成器抢设备。
  代价是 mpv 的子窗口不会跟着 Qt 布局走，`resizeMpvChildren()` 在 `resizeEvent` /
  `showEvent` 里手动 `MoveWindow` 同步。
- **VO 回退**：默认 `vo=gpu-next`；若 2 秒内 `vo-configured` 仍为 false，
  自动按 `gpu-next → gpu` 降档重载同一片源。
  （这个 libmpv 构建没有 `direct3d` VO，第三档是死代码，已删。）
- **进度条**：`sliderPressed` 时置 `m_seeking`，轮询不再回写滑块；
  `sliderReleased` 才真正 `seek absolute`，避免拖动过程里几十次 seek 请求。
- **浮层布局**：`MpvPlayerWindow` 不用 QLayout，`layoutOverlays()` 在 `resizeEvent` /
  `showEvent` / 全屏切换后按窗口尺寸手摆——片源栏占顶部 `height()` 中的固定一段，
  视频区从它下面开始铺到窗口底边，底栏再浮在视频区内部、详情面板挂在视频区左上角。
  这样既能"片源栏属于窗口、控制条属于画面"，也是真全屏能成立的前提
  （全屏时片源栏高度记为 0，视频区直接吃满整屏）。
- **鼠标穿透**：mpv 用 `--wid` 开的子窗口会吃掉鼠标事件（Qt 收不到点击，视频区就点不动）。
  `resizeMpvChildren()` 给每个子窗口加 `WS_EX_TRANSPARENT | WS_EX_NOACTIVATE`，
  事件落回 Qt 窗口，`MpvVideoHost` 再发 `onMouseMove / onClick / onDoubleClick`
  （`std::function`，不用 Q_OBJECT）。mpv 自己的 OSD 是关的，不冲突。
- **真人实拍档**：Anime4K 是给动画线条训练的，实拍素材提升很有限。
  这一档不用 shader，改走 mpv/libplacebo 自带的
  `scale=ewa_lanczossharp`、`cscale=ewa_lanczossharp`、`dscale=mitchell`、
  `deband=yes`（2 次迭代 / 阈值 48）、`sharpen=1.0`、`correct-downscaling=yes`，
  切回 AI 档时会把这几项恢复默认，避免两种效果叠在一起。
  其中 `correct-downscaling=yes` 是专门为"窗口比视频小"的场景加的：
  这时走的是缩小而不是放大，`scale` 用不上，真正影响清晰度的是在线性光下缩小。
  位置/时长**只在 `vo-configured` 为真之后才读**——刚 `FILE_LOADED` 时读
  `time-pos`/`duration` 会和播放线程抢状态。

#### 增强到底有没有生效（2026-12-19 实测取证）

用 `MEDIAHUB_MPV_AUTOTEST_SHOTS=<目录>` 让 mpv 自己在同一帧上按各档截图
（`screenshot-to-file ... window`，抓的是窗口里真正显示的样子），再用
`ffmpeg -lavfi psnr;[0:v][1:v]ssim` 和原画比：

| 场景 | 档位 | PSNR | SSIM | 结论 |
| --- | --- | --- | --- | --- |
| 854×480 → 1280×720（真的在放大） | 真人实拍 | 41.0 dB | 0.988 | 锐化 + 线性光缩小，边缘变实 |
| 同上 | Anime4K S | 29.3 dB | 0.937 | 线条/头发明显变干净 |
| 同上 | Anime4K M | 29.2 dB | 0.932 | 再干净一点，速度够 |
| 同上 | Anime4K VL | 29.9 dB | 0.933 | 和 M 接近，更慢 |
| 1280×720 → 2400×1266 窗口 | Anime4K M | 31.3 dB | 0.949 | 有变化但幅度小 |
| 1920×1080 → 1280×720 窗口（在缩小） | Anime4K M | 40.2 dB | 0.986 | **几乎看不出来** |

最后一行就是"开了增强感觉没用"的根因：**窗口比视频小**时画面是缩小的，
Anime4K 的放大 CNN 等于白跑（先放大再被缩回去），观感由缩放器决定。
这种场景要么把窗口拉到比视频大 / 全屏，要么用「真人实拍」档的新
`correct-downscaling`；判定办法是点底栏「对比原画」看同一帧的差别。
- **音轨**：`cycle aid`，统计栏显示 `音轨 #N codec`。B 站外挂音轨只有一条，
  本地 mkv 双音轨时才有可切换的对象。
- **音轨候选与自动补轨**：B 站 playurl 返回的每条音频流都带 `baseUrl` + 若干
  `backup_url`，它们指向不同 CDN 节点。现在解析时全部收集（最多 6 条），
  主窗口用 `|` 拼起来传给播放窗口；播放窗口先只把第一条作为 `audio-file=`，
  若 3 秒后 `aid` 仍是 `no`，就用 `audio-add <下一条> select` 挂备用节点，
  用户不用手动重开。日志里会打「音轨候选 N 条」和「音轨没加载上，改用候选 i/N」。
  注意：**由于 `audio-file=` 是文件级选项，URL 里混进 `|` 会被选项解析器判成
  `invalid parameter`，整条 `loadfile` 都失败**（踩过），所以一定要先拆再传。
  统计栏出现 `音轨 #no` 且没有候选可试，说明所有节点都被拒，重新解析一次即可。
- **快捷键靠焦点**：`MpvVideoHost` 设了 `Qt::StrongFocus`，`playSource` 之后主动
  `setFocus()`，否则焦点停在地址栏，空格只会往 URL 里打空格；
  `keyPressEvent` 里再判一次 `m_urlEdit->hasFocus()`，把输入中的按键让回去。
- **shader 用 `change-list`**：`glsl-shaders` 是列表选项，路径里带冒号，
  拼成一个字符串会被 mpv 当分隔符拆开，所以必须
  `change-list glsl-shaders append <path>` 逐条加。
  清空也要带 value（`clr ""`），少传一个参数会报 `invalid parameter`。
- **Anime4K v4 链条**：`Clamp_Highlights → Restore_CNN_{S,M,VL} → Upscale_CNN_x2_{S,M,VL}
  → AutoDownscalePre_x2`。`AutoDownscalePre` 负责在「源分辨率接近输出」时先降一档，
  避免先放大到 4K 再缩回 1080p 反而更糊。
- **mpv 打不开的东西**：网页用 MSE 分片播放的 `blob:` 流。**这是浏览器的设计**：
  视频数据直接进解码管线，JS 只能拿到 `blob:` 这种"只在当前进程有效"的假地址，
  宿主读不到网页"正在显示什么"。所以"高画质窗口直接读网页内容"在做不到之外，
  也不需要——正解是按站点接口把真实地址解析出来：
  - B 站视频详情页 → playurl（见 5.5）；
  - B 站直播间 → getRoomPlayInfo 的 http-flv（见 5.6）；
  - 其它 MSE 站点（YouTube、腾讯/爱奇艺等）目前仍是提示后放弃，
    这类站点要么自己维护解析器，要么继续用「AI 超分预览」在页面里抓帧增强。
  「AI 超分预览」之所以必须让网页继续播，就是因为它走的是"网页画一帧、我们截一帧"，不是读地址。
  本地的 http 测试服务器若不支持 Range，mpv 会报 `Cannot seek backward in linear streams`，
  这是服务器的问题，不是 VO 没起来。

### 5.5 B 站视频：playurl + Cookie 交给 mpv

B 站的 `<video>.currentSrc` 是 `blob:`，但真实地址藏在 playurl 接口里。现在
在 B 站 `/video/BV...` 页点「⛶ 高画质」会走这条链路：

1. **取 cid**：从页面 `__INITIAL_STATE__.videoData.pages` 按地址栏的 `?p=` 选分集；
   拿不到就调 `x/web-interface/view?bvid=`。
2. **WBI 签名**：`x/web-interface/nav` 拿 `img_key` / `sub_key`，按 64 项置换表混出
   mixin key，参数排序 + 过滤 `!'()*` 后 `md5(query + mixin)` 得到 `w_rid`。
3. **在页面上下文里 fetch playurl**：`x/player/wbi/playurl?bvid=&cid=&qn=127&fnval=4048&fourk=1`。
   因为是在页面里发请求，**自动带上浏览器的登录态**，所以能拿到账号权限内最高清晰度
   （未登录/非大会员就是 1080P，有权限会返回 4K/8K）。
4. **音视频分离**：B 站 DASH 是 video.m4s + audio.m4s 两条。视频作为主片源，
   音频用 `loadfile <video> replace -1 audio-file=<audio>` 作为**文件级选项**一起加载。
   （`audio-file` 不是运行时可写属性，直接 `setPropertyString` 会报 `property not found`。）
5. **Referer + Cookie**：Cookie 里有 HttpOnly 的 `SESSDATA`，页面 JS 读不到，
   所以用 WebView2 的 `ICoreWebView2CookieManager::GetCookies` 从宿主侧取，
   拼成 `Cookie: k=v; ...` 交给 mpv（实测 30–34 项）。
6. 播放前会先暂停网页里的 `<video>`，否则网页和 mpv 会双重出声。
7. **断流自动重连**：B 站的 CDN 地址是签名直链，连接被重置后（日志里表现为
   `tls: IO error: Error number -138` + `Will reconnect at <字节位置> in 0 second(s)`）
   mpv 只会拿着**同一条死链**反复重连，画面就永远停在最后一帧，而且界面不会报错。
   现在按"time-pos 是否还在走"判断卡死：网络源连续约 10 秒没有新进度，就自动重载
   同一片源并跳回原进度，最多两次；两次都失败会明确提示"回网页重新点一次高画质"
   （因为直链有 `deadline` 时效，过期后只能重新解析）。
8. **伪装成正常浏览器访问**：`play()` 里已经带 Chrome UA + Referer + Cookie，
   这次又补了 `Accept` / `Accept-Language` / `Origin`；mpv 侧统一设了
   `network-timeout=30`、`cache=yes`、`cache-secs=30`、`demuxer-readahead-secs=30`、
   `demuxer-max-bytes=256MiB`，以及 `stream-lavf-o=reconnect=1,...`，
   让 CDN 抖动 5–10 秒以内不至于立刻卡画面。
   注意 TLS 指纹改不了（mpv 用 OpenSSL，浏览器用 BoringSSL），但本次日志里是
   `error:0A000197 ... reason(407)`（unexpected EOF，对端直接关连接），
   说明不是握手被判定成机器人，而是连接中途被回收 —— 这种情况靠"多缓冲 + 快速重连"
   比改 UA 有用得多。

实测（本机，账号已登录、非大会员）：

| 视频 | 解析结果 | 播放 |
| --- | --- | --- |
| `BV1GJ411x7h7`（MV） | 1920×1080 25fps · 高清 1080P · HEVC | 满帧，音频 aac，4 条 shader |
| `BV1sB4y147MZ`（标称 8K） | 1920×1080 24fps（账号权限上限）· H.264 | 满帧，丢帧 0 |

已知限制：

- **番剧/付费内容**（`/bangumi/play/`）不走这条链路，仍是 `blob:` 提示。
- 清晰度上限由**账号权限**决定，接口按权限降级，不会报错。
- 直链带 `deadline` 时效（约 2 小时），过期后重新点一次「高画质」即可。
- 多 P 视频按地址栏 `?p=` 取对应分集；如果页面结构变动导致取不到 cid，会明确报错。

### 5.6 B 站直播：getRoomPlayInfo + http-flv 交给 mpv

直播间页面更难直接读：网页播放器同样用 MSE，`<video>.currentSrc` 是 `blob:`，
而直播没有"单文件"的概念。现在的做法是走直播自己的接口：

1. **房间号**：从地址 `live.bilibili.com/<号>` 取；取不到（比如停在直播首页）就报错，
   提示"当前页面不是 B 站直播间"。
2. **换真实 room_id**：`room/v1/Room/room_init?id=<号>`，顺便读出 `live_status`
   （0 未开播 / 1 直播中 / 2 轮播），失败提示能说清是"没开播"而不是笼统的"没地址"。
3. **取流**：`xlive/web-room/v2/index/getRoomPlayInfo?room_id=&protocol=0,1&format=0,1,2&codec=0,1&qn=10000&platform=web&ptype=8`。
   把 `stream[].format[].codec[].url_info[]` 全部摊平，按「http_stream/flv 优先 + current_qn 从高到低」
   排序，`host + base_url + extra` 拼成完整地址，最多留 4 条候选。
4. **交给 mpv**：`http-flv` 里画面和声音是一路，不需要外挂音轨；Referer 用
   `https://live.bilibili.com/`，Cookie 同样从 WebView2 取（实测 28 项）。
5. **直播的进度条**：地址命中 `.flv` / `live-bvc` / `live_` / `.m3u8` 时标记为直播，
   进度条禁用、时间栏显示 `LIVE`，`seekToSeconds` 直接忽略——flv 的 duration 是假值，
   让它去 seek 只会让画面乱跳。

实测（房间 2755958，原画）：

| 项 | 结果 |
| --- | --- |
| 解析 | `已拿到直播流：flv · qn=10000 · 候选 4 条` |
| 画面 | 1920×1080 60.0 fps · 解码 d3d11va · gpu-next · 音轨 #1 aac |
| 增强 | Anime4K M 档 4 条 shader 正常加载 |
| 界面 | 进度条禁用、时间栏 `LIVE` |

已知限制：

- **60fps 直播在 M 档会持续丢帧**（实测 20 秒约 1000 帧，`解码丢帧 0`，说明是渲染侧跟不上）。
  觉得卡就切到「轻量 S」；25–30fps 的点播没有这个问题。
- 直播流同样有 `expires` 时效，过期后重新点一次「高画质」。
- 番剧 / 付费直播间受账号权限限制，接口按权限降级。

### 5.7 视频中心 / 播放记录

左侧「视频」页列出在 MediaHub 里播放过的视频：

- 记录标题、地址、上次播放位置、总时长与进度百分比；
- 支持搜索、打开（重新载入并续播）、删除单条、清空；
- 数据存 `%APPDATA%/MediaHub/playlist.json`，播放中定期记录，退出时落盘。

收藏与历史记录分别由 `FavoriteStore` / `HistoryStore` 落到同一目录的 JSON。

---

## 6. AI 增强模块结构

```
MediaHub/Enhancement/
├── Core/
│   ├── IInferenceBackend.h      后端统一接口
│   ├── EnhancementEngine.h/.cpp 设备选择、回退链、会话生命周期、模型倍数探测
│   └── EnhancementLog.h/.cpp    统一日志（qDebug/qWarning，禁用 stdout）
├── Backend/
│   ├── OrtSessionSupport.h/.cpp 共用：进程级 Ort::Env、张量校验与读取
│   ├── CpuBackend.h/.cpp        CPU 推理（保留，永不删除）
│   └── DirectMLBackend.h/.cpp   DirectML 推理 + DXGI 枚举选卡 + 延迟加载
├── Image/
│   ├── ImageEnhancer.h/.cpp     图片分块超分辨率（任意倍率）
│   └── ImageEnhancementTest.cpp 命令行入口
├── Models/
│   ├── ModelCatalog.h/.cpp      模型注册表 + 内容分类 + 选型
│   ├── ClassifyProbe.cpp        分类器校准探针（独立编译，不入主构建）
│   ├── RealESRGAN_x4plus.onnx
│   ├── RealESRGAN_x2plus.onnx
│   └── RealESR-AnimeVideo-v3_x4.onnx
├── Offline/
│   ├── FfmpegLocator.h/.cpp     FFmpeg 查找与可用性判断
│   ├── VideoProbe.h/.cpp        ffprobe 读取视频信息
│   ├── OfflineVideoEnhancer.h/.cpp  解码→增强→编码 管道管线
│   └── OfflineVideoTest.cpp     命令行入口
└── Realtime/
    ├── RealtimeEnhancer.h/.cpp  实时调度：单槽位覆盖、按帧提交、统计
    ├── RealtimeFrame.h          帧结果结构
    └── FrameGrabber.h/.cpp      网页 canvas 取帧 + 增强叠加层（内嵌 LiveFrameProbe.js）
```

`Browser/` 里与实时相关的部分：

- `BilibiliPlayurl`：B 站真实播放地址解析（页面内跑 WBI 签名的 playurl 请求，
  再由宿主取 Cookie 交给 mpv），见 §5.5。

- `LiveFrameProbe.js`：页面侧脚本，负责选 `<video>`、canvas 抓帧、接收叠加帧、
  维护叠加层位置与显隐。
- `FrameGrabber`：把脚本注入当前标签，按 fps 请求帧，收到 JPEG 后解码成 `QImage`；
  增强结果再编码成 JPEG 推回页面画到 canvas 上。

`Pages/` 下是 7 个独立页面：

- `ImageEnhancePage`：AI 图片增强（拖拽/点选、队列、进度、取消、模型选择）。
- `VideoEnhancePage`：AI 视频增强（选视频、参数、进度、取消、日志）。
- `RealtimeEnhancePage`：实时增强（参数、预览、统计、启停）。
- `MpvPlayerWindow`：高画质播放窗口（libmpv，见 §5.4；配套的 `Player/MpvPlayer`
  负责 DLL 动态加载、`--wid` 嵌入、属性/事件轮询与 `glsl-shaders` 管理）。
- `VideoCenterPage`：视频中心（播放记录、进度、续播、搜索、删除）。
- `HistoryPage`：历史记录。
- `FavoritePage`：收藏。
- `SettingsPage`：设置（主题、模型默认值、断点续播、快捷键自定义），见 §8.6。

首页（浏览器外壳）和直播页目前直接在 `Mainwindow.cpp` 里构建，没有独立页面类。

> 所有页面都不使用 `Q_OBJECT`，回调统一用 `std::function` 传递，
> 目的是绕开 AutoMoc 在受限环境里派生进程的问题。新增页面请沿用这一约定。

### 6.1 后端接口

```cpp
class IInferenceBackend {
    virtual bool loadModel(const std::wstring& path, std::string& error) = 0;
    virtual bool run(const Tensor& input, std::vector<Tensor>& outputs, std::string& error) = 0;
    virtual void unloadModel() = 0;
    virtual bool isModelLoaded() const = 0;
    virtual std::string backendName() const = 0;
    virtual std::string deviceName() const = 0;   // 用于 §8.2「记录推理设备」
    virtual std::vector<int64_t> inputShape() const = 0;
    virtual std::vector<int64_t> outputShape(size_t index = 0) const = 0;
};
```

`run()` 是**同步阻塞**调用，调用方负责放到工作线程。

### 6.2 设备选择与回退链

```cpp
enum class DevicePreference { Cpu, Gpu, Auto };

bool EnhancementEngine::initialize(DevicePreference pref, std::string* fallbackReason);
```

`Auto` / `Gpu` 时的流程：

1. `DirectMLBackend::enumerateDevices()` 用 DXGI 枚举显卡，按
   `DedicatedVideoMemory + (独显 ? 1<<40 : 0)` 排序，**独显优先**（笔记本上 0 号常是核显）。
2. 尝试建立 DirectML 会话。
3. **任一步失败** → 记录原因 → 重建 `CpuBackend` → 继续工作。
4. `loadModel()` 还有**二级回退**：GPU 会话创建失败（驱动旧 / 算子不支持）时同样回退 CPU，
   错误信息里会带上 GPU 的失败原因。

`CpuBackend` 永远不会被删除或替换（交接书 8.1）。

### 6.3 DirectML 的三个硬约束

1. **必须** `DisableMemPattern()` + `SetExecutionMode(ORT_SEQUENTIAL)`，且同一 session
   不允许并发 `Run`。（官方 DirectML EP 文档要求）
2. **最怕动态 shape**。模型宽高是动态维，每次 shape 变化都会触发重新编译。
   解决：`AddFreeDimensionOverrideByName("height"/"width", N)` 把会话固定到当前分块尺寸；
   分块尺寸变化时由 `ImageEnhancer::ensureSessionTileSize()` 重建会话。
3. **不能硬链接**。`CreateDXGIFactory1` / `D3D12CreateDevice` /
   `OrtSessionOptionsAppendExecutionProvider_DML` 如果作为链接期导入，
   在 DLL 缺失或损坏时进程会在加载阶段直接退出（`0xC06D007E`），
   根本来不及回退。因此 `DirectMLBackend.cpp` 改为
   `LoadLibraryW` + `GetProcAddress` 延迟加载，失败时返回可读错误并回退 CPU。

### 6.4 分块算法

固定 patch 尺寸 `tile×tile`，核心区两侧各留 `overlap` 像素上下文：

```
maxCore = tileSize - overlap*2
columns = ceil(sourceWidth  / maxCore)
rows    = ceil(sourceHeight / maxCore)
stepX   = stepY = maxCore            // 关键：步长必须等于 maxCore
coreX   = column * stepX
patchLeft = coreX - overlap + pad
pad 需同时满足左右两侧：pad >= max(overlap, (columns-1)*stepX - overlap + tileSize - sourceWidth)
```

- 补边用**最外圈像素 clamp 延展**（不是补黑），避免画面边缘发暗。
- 写回只拷核心区，目标坐标 `coreX * SCALE + x`。
- 每一步都检查 `cancel` 原子标志，并回调 `progress(done, total)`。

> 已知历史坑：步长若用「均分」算法（`ceil(source/blocks)`），相邻核心区会互相重叠，
> 后一块的低上下文 patch 会盖掉前一块边缘，产生横竖条接缝。**步长必须等于 maxCore。**

默认 `tileSize = 256`、`overlap = 32`，可调。

---

## 7. 必须遵守的设计原则

1. **不要删除或替换 `CpuBackend`。** GPU 只是一条额外路径。
2. **不要把 AI 输出说成原生画质。** 必须分别记录并显示：
   Source Resolution / Enhanced Resolution / Model / Inference Backend。
   `EnhancementEngine` 在 `unloadModel()` 后仍保留 backend/device 名称就是为了这一点。
3. **离线与实时用不同管线。** 离线优先质量与完整性；实时优先帧率、延迟、资源占用。
   两者可共用模型与推理引擎，但不要共用调度策略。
4. **浏览器不依赖 AI 模块。** 模型加载失败时，网页浏览与原始视频播放必须照常可用。

---

## 8. 已知问题与后续工作

### 浏览器

已完成（本轮）：

- **浅色主题的"灰方块"**：根因是 `QWidget { background-color }` 这条规则同时命中了
  `QLabel` 和按钮，而按钮原先写的是 `background-color: transparent`，
  在主题切换 / 重绘时会残留一块块和窗口底同色的方格（白底上特别明显）。
  现在 `QLabel` 统一透明，侧栏 / 工具栏 / 标签栏里的按钮改成"和父容器同色"的实色，
  hover / checked 各自覆盖。

- **共享 WebView2 Environment**（`Browser/BrowserEnvironment`）：进程级单例，所有标签复用同一个
  Environment。同一 `userDataFolder` 同时只能有一个 Environment 进程组，各标签各建会导致第二个标签挂起。
- **事件只注册一次**：`NavigationCompleted` / `NavigationStarting` / `ProcessFailed` /
  `DocumentTitleChanged` / `ContainsFullScreenElementChanged` / `NewWindowRequested` 的令牌集中保存，
  析构时逐个 `remove_*`。
- **网页进程异常可感知**：监听 `add_CoreWebView2ProcessFailed`，渲染进程崩溃时自动 `Reload`。
- **内部新标签页**：`NewWindowRequested` 置 `put_Handled(TRUE)`，把 URL 交给 `MainWindow::createTab`
  在来源标签右边开新标签；target=_blank / 中键 / Ctrl+点击 / `window.open` 全部覆盖。
- **真正的全屏**：`setVideoFullscreen` 用 `setWindowState` + Win32 `SetWindowPos`（含
  `devicePixelRatioF()` 逻辑→物理像素换算），并延迟多次 `updateBounds()`；退出时只用
  `restoreGeometry()`。实测 1200×800 → 2560×1440@(0,0) → 还原 1200×800@(200,150)。
- **视频区域可拖动**：`QSplitter` 包住标签栈与下方面板，手柄 10px 且有 hover 高亮；
  `splitterMoved` 里同步 `updateBounds()`，避免 WebView2 保持旧尺寸被裁掉。
- **高 DPI 修复（重要）**：`put_Bounds` 单位是**物理像素**，原实现直接传 Qt 逻辑像素，
  在 125% 缩放下 WebView2 只画左上角一块。现已乘 `devicePixelRatioF()` 并 `qRound`。
- **全局快捷键**：`qApp->installEventFilter(this)` + `QApplication::activeWindow() == this` 判断，
  解决焦点落在 WebView2 原生子窗口时 F11 / Ctrl+T / Ctrl+W / Esc 收不到的问题。
  不用 `focusWidget()` —— 原生子窗口里它返回空。

仍待改进：

- 媒体检测靠每 3 秒执行一次整段 JS 轮询，开销偏高，后续应改为事件驱动。
- 地址栏输入后按回车偶发不触发 `returnPressed`（已加「访问」按钮兜底）。

### 高画质播放（libmpv）

已完成（2026-12-18）：

- `Player/MpvPlayer` + `Pages/MpvPlayerWindow`，工具栏「⛶ 高画质」按当前标签页的
  `<video>.currentSrc` 单独开窗播放，网页播放器不受影响（"挑一个视频单独跑高画质"）。
- 实测：本地 720p30、在线 mp4 24fps、在线 HLS 1080p60 + Anime4K VL 均满帧、0–1 丢帧。
- 崩溃排查：`mpv` 相关问题会直接把进程带走，`MpvPlayer::log()` 和窗口日志都会
  同时写统一日志 `%TEMP%\mediahub.log`（tag=`[mpv]` / `[ui]`，带毫秒时间戳），
  崩了也能看最后一步走到哪。另有一个只用于排查的自动测试入口（见 §9）。

已完成（2026-12-19，B 站 DASH 音轨加载失败）：

- **症状**：高画质窗口播 B 站视频一直停在「正在加载…」，日志里是
  `mpv 命令失败（invalid parameter）：loadfile …` 加
  `[mpv] Expected '=' and a value.`，而且**整个文件都没加载**（不只是没声音）。
- **根因**：外挂音轨原来是通过 `loadfile <url> replace -1 audio-file=<音频地址>`
  一起传的。`loadfile` 最后那个参数是**逗号分隔的选项列表**，而 B 站签名 URL
  里带 `orderid=0,3` 这种逗号，会把列表从中间截断，后半段 `3&lrs=…` 没有 `=`，
  mpv 解析失败 → 整条命令被拒 → 视频和音频都没起来。
  B 站早期签名里没有这个参数，所以是"以前能用、最近突然不能用了"。
- **修复**：`MpvPlayer::play()` 只用 `loadfile <url> replace`（不带任何选项），
  把音频地址存进 `pendingAudioUrl_`，等 `MPV_EVENT_FILE_LOADED` 之后再用
  `audio-add <url> select` 单独挂。`audio-add` 是单参数命令，URL 里的
  逗号、`&`、`=` 都不会被当成列表分隔符。
- **验收**：新增 `MEDIAHUB_MPV_AUTOTEST_AUDIO=<音频地址>` 自动测试入口，
  用 `%TEMP%\a,b.mp4`（文件名带逗号、含 AAC 音轨）复现 DASH 音视频分离。
  结果：`文件已加载` → `已挂载外挂音轨` → 统计显示 `音轨 #1 aac`。

已完成（2026-12-19，增强自动决策）：

- **尺寸守卫（治"感觉不明显"的根因）**：`updateSourceGuard()` 每轮轮询拿
  `video-params/w|h` 和画面区实际尺寸比较，源分辨率不小于窗口时（进入阈值 0.99、
  退出 0.90，带迟滞防抖动）跳过 Anime4K 的 `Upscale_CNN` 与 `AutoDownscalePre`，
  只留 `Clamp_Highlights + Restore_CNN`（修线条），缩小交给
  `scale=ewa_lanczossharp` + `correct-downscaling=yes`。
  之前 1080p 源在 720p 窗口里等于"先放大到 4K 再缩回窗口"，纯白烧 GPU，
  这就是开了增强却看不出差别的真正原因。
- **自动降档**：`checkAutoDowngrade()` 每 3 秒统计一次 `frame-drop-count` 增量，
  ≥15 帧（≈5 帧/秒）就自动降一档，顺序 `VL → M → S → 真人实拍`，
  每部片源最多降 2 次，降档会在日志和信息条上标出来（`已自动降档`）。
  阈值单位是帧数，不依赖 fps，所以 24/60fps 片源判定一致。
- **顶栏常驻信息条**：标题同一行右侧显示
  `1280×720 · 59.9 fps · Anime4K M · 丢帧 3`，命中守卫时追加 `源≥窗口未放大`。
  之前这些数据只在默认收起的「详情」面板里，用户没有判断依据。
- 验收（`MEDIAHUB_MPV_AUTOTEST` 三组，均为 1280×720 源）：
  1280×720 窗口 → `源≥窗口未放大`，shader 2 条（Clamp + Restore）；
  1600×1000 窗口 → 正常全链，shader 4 条；
  2560×1440 窗口 + VL 档 → 无丢帧、不误降档。
  降档链路另用临时阈值（≥1 帧）验证过 `VL → M → S` 两级与信息条标注，之后已还原为 15 帧。

已完成（2026-12-19，放大层数自适应 + 自动档）：

- **问题**：AI 档的链条固定只叠一级 `Upscale_CNN_x2`，剩下的放大倍数由 mpv 的
  `scale=bilinear` 收尾。360p 源放到 1080p/1440p 窗口（3～4 倍）时，等于
  "CNN 放到 2 倍 + 双线性再拉 2 倍"，画面后半截发糊，用户感知就是"开了增强也没变清楚"。
- **改法**：`applyShaderPreset()` 用 `m_viewWidth / m_srcWidth`（取横纵较大者）算倍率，
  超过 2.2 倍就叠**第二级** `Upscale_CNN_x2`，让整段放大都走 CNN；
  零头倍数改用 `scale=ewa_lanczossharp`（不再是 bilinear），并保持
  `correct-downscaling=yes` 处理"CNN 放大超过窗口再缩回"的情况。
- **新增档位「自动：按窗口倍率放大（动画向）」**（`auto`，下拉第 3 项）：
  自动决定放大层数并固定用 M 模型，适合"低清源投到大窗口/全屏"这种最需要放大的场景。
- **信息条新增放大说明**：命中放大时显示 `放大 3.0×（CNN×2 层）`；
  命中尺寸守卫时显示 `1.0× 无需放大`；真人实拍档显示 `锐化 + 去色带（不放大）`。
- **守卫分支补了 `sharpen=0.5`**：1080p 源缩进 1080p 窗口时真正影响观感的是缩小锐度，
  之前只做 `correct-downscaling` 不加锐，看起来偏软。
- 验收：640×360 源 + 1920×1080 窗口 + 自动档 → 日志
  `已启用 Anime4K M 档（5 个 shader，放大 3.00× / 2 层）`，信息条
  `640×360 · 30.0 fps · 自动放大 · 丢帧 5 · 放大 3.0×（CNN×2 层）`；
  同源关档对比 SSIM 0.9466，4 倍裁切下头发与衣领的分界线从灰糊变成清晰描边。
  1280×720 源 + 相同窗口 → 仍走守卫，`源≥窗口未放大`，未误挂放大链。

仍待改进 / 已知限制：

- **`blob:` 流**：B 站视频详情页已通过 playurl 解决（§5.5）；其余 MSE 站点
  （YouTube 等）仍然只能提示后放弃，需要各自做解析器。
- **B 站番剧/付费内容**（`/bangumi/play/`）尚未接解析链路。
- **`vo-configured` 的 2 秒守卫是启发式的**：http 服务器不支持 Range 时也会报
  `partial file` 并触发一次 VO 切换，日志里会看到一次无意义的「改用 gpu 重试」。
- 窗口关闭只是 `hide()`（mpv 实例保留以便下次秒开），要彻底停解码需在 `closeEvent` 里
  `stop()`；如果你希望「关窗即释放显存」，改这一处即可。
- **高画质窗口必须是没有父窗口的顶层窗口**：mpv 用 `--wid` 自己建子窗口，
  如果这个窗口挂在 `MainWindow` 下面，Qt 在显示 / 重排 / 切换父窗口时会重建 native
  HWND，mpv 仍在往旧句柄画，结果就是 `FILE_LOADED` 之后 1 秒内 **0xc0000374 堆损坏**。
  改成 `new MpvPlayerWindow(nullptr)` 之后同一路径连跑不再崩。
  代价是它不归 Qt 对象树管：`MainWindow` 析构里 `delete mpvWindow`，
  `closeEvent` 里 `mpvWindow->close()`，改代码时别漏。
- **多实例**：同一个 WebView2 配置目录只能被一个进程组占用，第二个实例会网页区全黑。
  现在用命名互斥量 `Local\MediaHub.WebViewProfile.v1` 检测，冲突时自动改用
  `WebView2-<PID>` 目录；也可以用环境变量 `MEDIAHUB_WEBVIEW_DIR` 强制指定。
  注意：副实例不共享登录状态。
- **`0x800700aa`（ERROR_BUSY）"浏览器创建失败"的真相**：这个错误码不是配置写不进去，
  而是配置目录被**另一个进程组**占着。实测分两种：
  1. 同权限级别的两个 MediaHub：WebView2 会共享同一个浏览器进程，**不会**报错；
  2. 目录被**提权（管理员）启动的残留 MediaHub** 或它的 `msedgewebview2` 子进程占着：
     跨权限级别无法共享，新进程一创建控制器就直接 `0x800700aa`。
  关键在于错误发生的时机是 `CreateCoreWebView2Controller`，而不是
  `CreateCoreWebView2Environment`（后者不锁目录，所以环境能建好、控制器一定失败）。
  修复分两层：环境层失败会换 `WebView2-busy-<pid>-<ms>` 重试；控制器层失败会把
  Environment 一起丢掉、换目录重建，最多两次，之后才报错并提示"先关掉所有 MediaHub
  实例或在任务管理器里结束残留进程"。网页侧的状态都会写进 `%TEMP%\mediahub_web.log`，
  排查"网页区空白"先看这个文件。
  排障开关：`MEDIAHUB_WEBVIEW_FORCE_BUSY=1` 会把第一次控制器创建强制判成 busy，
  用来验证换目录重试整条链路（真机上很难稳定制造跨权限占用）。
- 高画质窗口和「AI 超分预览」页目前互不影响、也可以同时开，但两个都在吃 GPU，
  建议后续在设置里加一个互斥开关。
- **调试期间踩过的坑（别重复）**：`main.cpp` 里 `MainWindow window;` 若写在 `else {}`
  块里，块结束就析构，窗口一闪而过——必须放在函数作用域或堆上。
- **改 `MpvPlayer.h` 之后必须 touch `MpvPlayerWindow.cpp` 再构建**（2026-12-19 实测）：
  ninja 没有把 `Player/MpvPlayer.h` 记进 `MpvPlayerWindow.cpp.obj` 的依赖，
  改头文件只重编了 `MpvPlayer.cpp`，于是 `MpvPlayerWindow.cpp.obj` 里
  `MpvPlayer m_player;` 的内嵌布局还是旧的（少了 `pendingAudioUrl_` 成员），
  链接后一加载片源就 **0xC000041D / 0xC0000005** 直接崩，日志停在「开始加载」。
  规避：`(Get-Item ...MpvPlayerWindow.cpp).LastWriteTime = Get-Date` 后再 build，
  或者干脆对这类"按值内嵌"的类改头文件时做一次 clean。
- **同理，改 `Pages\MpvPlayerWindow.h` 之后要 touch 所有 include 它的翻译单元**
  （2026-12-19 实测）：`main.cpp`、`Mainwindow.cpp`、`MpvPlayerWindow.cpp`。
  只重编 `.cpp` 的话，`main.cpp` 里 `new MpvPlayerWindow` 用的还是**旧的类大小**，
  新成员写到堆外，一播片源就 **0xC0000374（堆损坏）**——日志里什么都没有，看着像随机崩。
  一条命令搞定：
  ```powershell
  Select-String -Path "MediaHub\*.cpp","MediaHub\*.h","MediaHub\Pages\*.cpp" -Pattern 'MpvPlayerWindow\.h' |
    ForEach-Object { (Get-Item -LiteralPath $_.Path).LastWriteTime = Get-Date }
  ```
  规律：**本工程 ninja 的头文件依赖不可靠，改任何 .h 都按"谁 include 谁 touch"处理。**

### AI / 性能

- **实时增强已可用，但仍不是满帧率。** 默认 v3 在 640×360 输入下约 4.2 fps（每帧约 207–246 ms），
  1080p→4K 30fps 需要 8.3 MPix/s，目前靠「低延迟追帧 + 主动丢帧」保证画面跟随。
- **ONNX 逐帧实时已被实测否决（2026-12-18）**：三档输入实测 640×360 / 426×240 / 213×120
  分别只有 4.8 / 7.2 / 23.7 fps，且抓帧链路本身要 31–45 ms（物理上限约 20–30 fps）。
  实时路线改为：WebView2 负责浏览，检测到可播直链时切内嵌 libmpv，
  用 mpv `glsl-shaders` 挂 Anime4K（顺带 `AutoDownscalePre` 与掉帧守卫）走 GPU 零拷贝；
  图片与本地视频增强继续用 ONNX（后者建议配 vs-mlrt / TensorRT 提吞吐）。
- **重复启停曾导致统计虚高**：页面脚本的 `message` 监听器在 `stop()` 时没有移除，
  第 N 次启动后一次回包会送回 N 帧（实测 1× / 1.8× / 2.8×）。现在 `stop()` 调 `dispose()`
  移除监听器并清理叠加层，宿主侧再按 `seq` 去重，面板显示已回到「请求 ≈ 收到」。
- **实时叠加层会挡住原生控件**：已用「鼠标移到控制条区域时临时隐藏叠加层」规避，
  但各站点播放器布局差异大，底部保护区是按视频矩形底部 72px 估算的，
  遇到贴边控件或自定义皮肤可能需要调 `isOverControls()` 里的带宽。
- **没有实现 NV12 零拷贝**：实测 CPU 侧（分块拼装 + 写回）只占总耗时 **5.1%**
  （1024×640 共 564 ms 中仅 30 ms），推理本身占 94.1%。所以零拷贝最多省 5%，
  投入产出比极差，已放弃。
- DirectML EP 处于 sustained engineering，ONNX Runtime 新特性已转向 WinML。长期选型需关注。
- **x2 模型已补齐**（2026-12-17），探测正常；但吞吐只有约 0.8 MPix/s，
  实时仍以 v3 为默认，x2 仅作 2 倍输出选项。
- 内容分类器（动画 / 实拍）用两个特征双票制：最大同色格占比 ≥ 0.12 且色度集中度 ≥ 0.44
  才判为动画。实测 5/5 全对，但**宁可判实拍用通用模型**，避免动漫模型洗掉实拍纹理。

### 离线视频增强

- 管线是 `ffmpeg 解码 → 本进程增强 → ffmpeg 编码`，两段都走管道，不落中间文件。
- **依赖 FFmpeg**：把 `ffmpeg.exe` / `ffprobe.exe` / `LICENSE.txt` 放到以下任一位置：
  1. 环境变量 `MEDIAHUB_FFMPEG_DIR` 指向的目录
  2. `<程序目录>/ffmpeg/` 或 `<程序目录>/`
  3. 仓库根的 `third_party/ffmpeg/`（程序会向上查找 6 级）
- **编码器自动选 NVENC**：启动后第一次需要编码时，用
  `nullsrc=s=256x144:d=0.2 -c:v h264_nvenc` 试编一次，
  成功就用 `h264_nvenc`（`-preset p5 -tune hq -rc vbr -cq <crf> -b:v 0`），
  失败或没有 N 卡就回退 `libx264 -crf`。结果进程内缓存，不会反复探测。
  实测 960×540→3840×2160 24 帧：2.67 fps → **2.95 fps（约 +10%）**，
  提速有限是因为 4K 推理仍占大头；想再快得上 TensorRT / vs-mlrt。
  强制用 CPU 编码：把 `OfflineVideoOptions::videoCodec` 设为 `"libx264"`。
  探测失败时日志里有 `[MediaHub/AI] NVENC 探测失败：...`，带退出码和 stderr 前 200 字节。
- 用的是 BtbN 的 **GPL 版**构建（`ffmpeg-master-latest-win64-gpl`），
  因为 `libx264` 是 GPL。自用和小范围分发没问题；若要闭源商用需换成 LGPL 版并改编码器。
- **输出高度上限**是必要的：4x 模型会把 720p 变成 5120×2880，页面默认限到 1440 px 再做一次
  ffmpeg 缩放。

### UI

- 视频中心、收藏、历史记录已接入本地 JSON；设置已独立为 `SettingsPage`（§8.6）；
  首页 / 直播仍在 `Mainwindow.cpp` 内构建，直播页功能较薄。
- 主题切换通过重建全局 QSS 实现；WebView2 原生子窗口不跟随主题，需要 `put_BackgroundColor`。
- **原生标题栏默认是白的**：QSS 管不到 Windows 标题栏，深色主题下顶部会留一条白条。
  现在用 `DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, …)`
  染黑（失败再试 19），之后 `SetWindowPos(SWP_FRAMECHANGED)` 让系统立刻重画。
  主窗口在构造 / 切主题时调，高画质窗口在构造 / `setDarkTheme` 时调。
- **网页里悬浮的网址小气泡**：那是 WebView2 自带的"状态栏"——鼠标停在链接上时
  弹一个白底气泡显示目标 URL（B 站直播视频区有一层透明链接，所以总显示
  `https://www.bilibili.com`）。`ICoreWebView2Settings::put_IsStatusBarEnabled(FALSE)`
  关掉即可，不用改页面。
- AI 图片页的模型行与 AI 超分预览页的参数行已改为网格布局，1280 宽窗口下不再互相压盖。

### 增强能力待办（2026-12-19 定稿）

按「先让增强做对、做可见，再补算法」的顺序排：

1. ~~尺寸守卫 + 自动降档 + 顶栏信息条~~（已完成，见上一节）。
   ~~放大层数自适应 + 「自动：按窗口倍率放大」档~~（已完成，见 8.2「放大层数自适应」）。
2. **通用降噪 / 去模糊模型**：当前只有 Anime4K 的线条修复与 deband，缺少通用模型。
   可参考 `mpv-cHiDeNoise-AI`（animeojisan）自带的 `vs-plugins/models/55ai/` ONNX 模型集，
   挑轻量的接进 `Enhancement/Models`，走现有 `ModelCatalog` 与 ONNX 离线/图片链路。
3. **补帧**：完全没有。现实做法是 VapourSynth + vs-mlrt/TensorRT 的 RIFE，
   但 mpv 进程内接入成本高（`video-sync=display-resample`、每帧推理延迟、音画同步），
   属于独立一轮的大工程；先做 24fps 动画 24→48 的离线验证，再考虑实时。
4. **WebGPU 可行性 demo（只验证，不产品化）**：30 行页面测 WebView2 里
   WebGPU 是否可用、每帧合成拷贝开销多少。参考 WebSR / Anime4K-WebGPU。
   目标是先拿到数字：1080p 能不能到 30fps，不能就不碰。

### 实时超分可行性实测（2026-12-19，TensorRT 11.5 FP16）

问题：DirectML 走 ONNX 时 360p→1440p 每帧 225 ms（4.4 fps），720p→1440p 每帧 4.2 s。
结论：**后端换成 TensorRT 就够用了**，不用改模型、不用换算法。

环境（一次性，装在沙箱 Python 3.13 里，不污染系统 Python）：

```powershell
pip install --no-cache-dir -i https://pypi.tuna.tsinghua.edu.cn/simple tensorrt cuda-python onnx numpy
# tensorrt 11.5 的 libs 包会现编一个 ~1.96 GB 的 wheel，下载+构建约 8-10 分钟；
# pycuda 不要装（需要本地 CUDA 工具链编译，必失败）。
```

**TRT 11 的 API 变化（踩坑记录）**：

- 没有 `BuilderFlag.FP16`，也没有 `NetworkDefinitionCreationFlag.EXPLICIT_BATCH`（默认就是显式 batch）。
- `ITensor.dtype` 只读，改不了输入精度。
- 整网 FP16 的做法是**逐层标**：

```python
for i in range(network.num_layers):
    L = network.get_layer(i)
    L.precision = trt.DataType.HALF
    for j in range(L.num_outputs):
        L.set_output_type(j, trt.DataType.HALF)
```

实测（RTX 5060 Laptop，驱动 621.01，RTX 5060 8 GB）：

| 输入 → 输出 | 模型 | 每帧 | 等效帧率 | 对比 DirectML |
|---|---|---|---|---|
| 640×360 → 2560×1440 | RealESR-AnimeVideo-v3 x4 | 33.5 ms | **30.0 fps** | 225 ms（快 6.7 倍） |
| 854×480 → 3416×1920 | 同上 | 58.6 ms | 17.1 fps | — |
| 1280×720 → 5120×2880 | 同上 | 145.4 ms | 6.9 fps | — |
| 640×360 → 2560×1440 | realesr-general-x4v3（实拍） | 65.8 ms | 15.2 fps | — |

- 引擎构建：360p 约 9 s、480p 约 11 s、720p 约 19 s，engine 只有 2.6–5 MB，可缓存复用。
- **正确性**：TRT FP16 输出与 DirectML FP32 输出逐帧对比 SSIM 0.9803（差异来自参考侧 h264 编码），
  4 倍裁切肉眼一致，不是"快了但画面坏了"。

由此得出的产品结论：

1. **360p → 1080p/1440p 实时是能做的**（30 fps 刚好卡住 30 帧片源的实时线），
   这正好是"老番 360p/480p 放大"这个最核心的场景。
2. 720p → 2K/4K 实时仍然不行（6.9 fps），这条继续留在离线。
3. 通用（实拍）模型比动画模型慢一倍，实拍实时超分只到 15 fps，够"半实时"不够 30 fps。
4. 真正要接进播放器，还差"逐帧推理塞进 mpv"这段工程：主流做法是
   VapourSynth + vs-mlrt（TensorRT 后端）挂 `vapoursynth` 滤镜，
   或者在 mpv 外面自己抓帧、推理、回送。这是一整轮的工作量，不是改几行。

### 实时 TensorRT 超分已接进播放器（2026-12-19 实现，实验档）

**最终没用 VapourSynth**。原因写在踩坑记录里：vs-mlrt v15.16 的 `vstrt.dll`
只导出 `VapourSynthPluginInit`（API 3），而 VapourSynth R82 已经拒绝 API 3 插件
（`Plugin uses API 3, which is no longer supported`），版本对不上，这条路走不通。
改成**外部进程放大 + mpv 自定义只读流**：

```
ffmpeg 解码(360p) → TensorRT FP16 ×4(Real-ESRGAN 动画模型) → rgb24 打包
   → python 助手写 stdout → C++ 用 CreatePipe 接住
   → mpv_stream_cb_add_ro("mediahub-trt") 喂给 libmpv
   → mpv 用 --demuxer=rawvideo 接成 2560x1440@30 的视频（音轨仍挂原片）
```

关键实测（RTX 5060 Laptop 8 GB）：

| 环节 | 耗时 |
| --- | --- |
| 推理本身（360p→1440p，FP16） | 8.3 ms |
| D2H 回读 + 打包 + 写管道（**引擎尾巴焊了 Mul/Clip/Cast(uint8)**） | 约 14 ms |
| 端到端（含 ffmpeg 解码） | **22.2 ms/帧 ≈ 45 fps** |
| 播放器里跑 20 秒素材 | 丢帧 0（2560×1440@30） |

要知道的几个坑：

1. **引擎必须把后处理焊进图里**：ONNX 末尾接 `Mul(255) → Clip(0,255) → Cast(uint8)`，
   输出直接是 uint8 平面帧。不这么做就得在主机侧把 44 MB 的 float 结果转成
   uint8，numpy 一路 `clip*255` 要 27 ms，直接吃掉实时余量。
2. **mpv 的 rawvideo 参数是 `demuxer-rawvideo-w/h/fps/mp-format`**，
   不是 lavf 的 `video_size/pixel_format`；传错了 mpv 会按默认 1280x720@25 解，
   画面比例全错但日志里不报错。
3. **ffmpeg 子进程的 stderr 不能接管道**：`-v error` 也偶尔有输出，4 KB 缓冲写满就死锁。
4. **`Popen(bufsize=0)` 读管道会卡死**，让它用默认缓冲即可。
5. **`mpv_stream_cb_info` 的 `read_fn` 和 `close_fn` 都必须给**，少一个 mpv 直接
   `required read_fn or close_fn callbacks not set`。

使用与限制：

- 按钮在「高画质播放」底栏：`TRT 超分`。只对**本地文件**有效（在线源是 HTTP，
  这条路要自己下完或边下边喂，暂不支持）。
- 首次播放某个分辨率会**构建 TensorRT 引擎，约 40 s**（结果缓存到
  `%LOCALAPPDATA%\MediaHub\engines\<模型>_<W>x<H>_u8_fp16.engine`，之后秒开）。
- 目前**不支持拖动进度条**：seek 需要重开助手进程并重新建流，还没做。
- 依赖：Python（`MEDIAHUB_TRT_PYTHON` 可指定，默认用本机的沙箱解释器）+
  `tensorrt==10.16.1.11`、`nvidia-cudnn-cu13`、`cuda-python`、`opencv-python-headless`、
  `onnx`；助手脚本在 `tools/trt_upscale/trt_helper.py`。
- 自动测试：`MEDIAHUB_MPV_AUTOTEST_TRT=1`（`_TRT_DELAY` 控延迟，
  `_TRT_SHOT=<png>` 到 11 s 存一张画面）。


### HTTP 实时画质提升（2026-12-20 实现）

在线源（B 站、直播 http-flv）没有本地 TensorRT 那条「外部进程超分」的快车道，所以这一档全部走 GPU 管线内提升，三项已落地并回归：

1. **240Hz 帧率匹配**（`MpvPlayer::start()`）：`video-sync=display-resample` + `interpolation=yes` + `tscale=oversample`。源帧率（24/30/60）现在按 240 Hz 均匀铺在时间轴上，而不是靠重复帧；横向摇镜、弹幕滚动不再跳格。
2. **libplacebo 画质底座补齐**（同处，全局选项）：`sigmoid-upscaling`（高光不糊）、`linear-downscaling`（缩小保持亮度）、`scale-antiring=0.7`（压缩放振铃）、`dither-depth=auto` + `temporal-dither`（去 8 bit 色阶断层）、`deband-grain=8`（配合已有 deband 补微颗粒）。与「增强档位」解耦，任何档位都生效。
3. **轻降噪开关**（底栏「降噪」按钮，只对低码率在线源建议开启）：
   - ffmpeg 侧方案不可用——本机这套 libmpv 的 lavfi 滤镜集里**没有 `hqdn3d`，也没有 `cas`**（`No such filter`），已弃用。
   - 改用 GPU 侧 Anime4K `Denoise_Bilateral_Median.glsl`，由 `setShaderChain()` 自动**插在 shader 链最前**：先压噪点，再放大/修线，避免 CNN 把噪点当细节一起放大。
   - 实测（640×360、叠加 σ=9 固定噪声的静止源，自动截图对比）：平坦区标准差 **9.75 → 6.49（降噪 33.4%）**，细节边缘基本不动。
   - 性能：1920×1080@60 + Anime4K M 档 + 降噪，**丢帧 0**。

验证入口：`MEDIAHUB_MPV_AUTOTEST=<文件>` + `MEDIAHUB_MPV_AUTOTEST_DENOISE=1` + `MEDIAHUB_MPV_AUTOTEST_FRAME="5000:<png>"`；日志 `%TEMP%\mediahub_mpv.log` 会打印最终 `glsl-shaders` 链。Anime4K 的 `Upscale_Denoise_CNN_x2_*`（放大+降噪合一）已一并下载到 `assets/shaders/anime4k`，尚未接进档位。

### B 站换源：码率优先选流 + 自动换节点（2026-12-20）

原来的选流只按「分辨率 → 帧率 → 画质 id」排序，同一个清晰度下 B 站会返回多条流（不同编码 AVC/HEVC/AV1、不同码率），经常拿到同档里码率最低的那条，表现就是「1080P 但还是糊」。现在改成：

1. **先锁最高画质档**（`dash.video` 里 id 最大的那一组），**再按 `bandwidth` 从高到低挑**，码率相同才比编码效率（AV1 > HEVC > AVC）。画面好坏最直接的指标就是码率。
2. **换源候选**：选中的那条先给主地址 + `backupUrl`（不同 CDN 节点），再补上「同档其它编码」和「更低一档」各一条，最多 6 条。
3. **7 秒看门狗**：交给 mpv 之后 7 秒还没触发「文件已加载」，就自动换下一条候选（节点 403、TLS 断流、本机解不出这个编码都走这条路），不用重新点「高画质」。
4. 日志里直接打出实际拿到的画质、编码和码率，例如 `已拿到 DASH 流：1920×1080 60fps · 1080P 高码率 · HEVC · 6.0 Mbps`，另外列出这个视频可选的画质清单。

回归：
- 选流单测（`%TEMP%\test_pick_source.js`，直接 eval 真实的 `kResolveScript`，喂假的 playurl）：4 条流里正确选中 `1080P+ / HEVC / 6.0 Mbps`，候选顺序 = 主地址 → backup → 同档 AV1 → 1080P → 720P。
- 换源集成测试：本地 HTTP 服务让主地址返回 403、第二条正常，日志按预期出现 `主地址 7 秒没加载上，自动换源…` → `换源 → 候选 2/2` → `文件已加载`，播放 0 丢帧。

### TensorRT 超分扩展到 HTTP 源（2026-12-20）

原来 TRT 超分只吃本地文件（`currentSource()` 是 `http` 就直接拒绝）。现在整条「ffmpeg 解码 → TensorRT ×4 → rgb24 → mpv 自定义流」的管子对在线源一样能用：

1. **探测**：`ffprobe` 走在线地址时补 `-headers "Referer: … / Cookie: …"` + `-referer` + 浏览器 UA，超时放宽到 20 秒。少这几个头，B 站 CDN 直接 403，表现是「拿不到分辨率」而不是网络问题。
2. **助手进程**：`trt_helper.py` 新增 `--referer` / `--cookie`，ffmpeg 侧同样用 `-headers` 传下去（`-headers` 必须在 `-i` 之前）。
3. **音轨**：在线源如果带独立的音频候选（B 站 DASH），音轨直接用音频地址挂，不用再拉一遍视频；否则把源自己挂成音轨。
4. **尺寸守卫**：×4 是面积 16 倍，超过 4K（`outW*outH > 3840*2160`）直接拒掉并提示改用 Anime4K。也就是说 TRT 这条路的适用范围是 **≤ 960p 输出 4K 以内**，实际就是 720p 及以下（720p → 2880×1620 可跑，1080p → 7680×4320 显存放不下）。
5. **开关语义**：关掉 TRT 时按原来的 referer / cookie / 音轨候选重新拉原片，不再丢登录态。

实测（本机，RTX 5060 Laptop 8 GB）：

| 项 | 结果 |
|---|---|
| 本地 HTTP 源 + Referer 校验（不给 Referer 返回 403） | 探测通过 → 超分子进程启动 → 播放 **2560×1440 @30fps，丢帧 0** |
| 日志 | `TRT：已启动超分子进程`，INFO 显示 `TensorRT ×4 超分` |
| 截图 | `%TEMP%\trt_http.png`（应用内实际画面） |

限制（没变）：拖进度条仍不支持（seek 要重开助手进程）；首次播某分辨率要建引擎约 40 秒（缓存到 `%LOCALAPPDATA%\MediaHub\engines`）。

### 输出分辨率可选：按用户指定的目标超分（2026-12-20）

底栏「画质增强」右边加了「输出」下拉框：`自动（跟窗口）` / `1080P` / `1440P` / `2160P` / `原尺寸（不放大）`。选固定值后倍率不再跟窗口走，而是 `目标高度 ÷ 源高度`：

| 倍率 | 走的路径 | 理由 |
|---|---|---|
| < 1.02（目标不高于源） | Restore 修线 + EWA Lanczos + `correct-downscaling` | 没有放大空间，此时影响观感的是缩小的锐度 |
| 1.02 – 1.5 | Restore + EWA Lanczos Sharp（跳过 CNN） | CNN 最小 2 倍，1.33× 等于"放到 2 倍再缩回"，代价翻倍收益极小 |
| 1.5 – 2.2 | 1 级 `Upscale_CNN_x2` | 一次 2 倍刚好覆盖 |
| 2.2 – 4.2 | 2 级 `Upscale_CNN_x2`（4×） | 360p→1440P 这类 |
| > 4.2 | 2 级 CNN + EWA 补零头，并提示超限 | CNN 最多 4× |

不合理的组合会直接说清楚，而不是闷头跑：
- 目标 ≤ 源：`目标 1080P 不比源（1920×1080）高，没有放大空间：改走「修线条 + 高质量缩小」`
- 倍率 > 4.2：`目标 … 需要 X× 放大，超过 CNN 的 4× 上限：两级 CNN 放 4 倍，剩下的零头交给 EWA Lanczos`
- 高成本组合：`提醒：1920×1080 源超到 2160P，等于每帧按 3840×2160 渲染，5060 上 60fps 大概保不住；掉帧会自动降档`
- 「真人实拍」档不支持固定输出：会提示改用 Anime4K 档（那一档只跟窗口）。

实测（1600×900 窗口，Anime4K M）：

| 源 → 目标 | 结果 |
|---|---|
| 640×360 → 1440P | 放大 4.0×（CNN×2 层），丢帧 0 |
| 1920×1080 → 1440P | 目标 1440P · 1.33× EWA 缩放（跳过 CNN），丢帧 0 |
| 1920×1080 → 2160P | 放大 2.0×（CNN×1 层），丢帧 0，并打印高成本提醒 |
| 1920×1080 → 1080P | 提示没有放大空间，走缩小路径 |
| 640×360 → 原尺寸 | 原尺寸（不做超分） |

注意语义：目标分辨率决定的是**增强链的渲染尺寸**；最终画面仍由 mpv 缩放到窗口。所以在 2K 屏上最大化 + 选 1440P，才是真正的 1:1 输出。

### AI 超分预览页：目标输出 + 预算判断（2026-12-20）

左侧栏「AI 超分预览」页原来只有「输入高度上限 / 输出高度上限」两个 SpinBox，用户得自己算"输入 × 倍率"。现在加了：

- **「目标输出」下拉**：`自动（输入上限 × 模型倍率）` / `1080P` / `1440P` / `2160P`，选中后直接写进「输出高度上限」；
- **「方案」行**：实时算出 `先降到 Np → 模型 ×k → 输出 Mp（比输入大 r×）· 约 X ms/帧，f fps 的预算是 Y ms`，跟不上就标 `⚠ 跟不上`；
- **开跑前三条判断写进日志**：① 输出上限 ≤ 输入上限（等于没放大）；② 输出超过屏幕物理高度（多出的像素看不到）；③ 估算耗时超预算时，给出"输入降到多少 p"和"fps 降到多少"两个可行解；
- **运行后实测兜底**：用真实 `enhanceMs` 的滑动平均对比 `1000/fps`，真的跟不上时提示一次（不刷屏）。

估算用的分块耗时（192 px 块，本机实测）：general-x4v3 11 ms、animevideov3 15 ms、anime6b 47 ms、x2plus 70 ms、x4plus 175 ms，另加 40 ms 固定开销（取帧/缩放/回传）。

实测（默认 animevideov3 + 输入 360p + 输出 1440P + 15 fps）：界面直接显示 `约 130 ms/帧，15 fps 的预算是 67 ms ⚠ 跟不上`，与 README 早先记录的"360p 再 4x 约 150 ms/帧"同量级。

### 字幕、倍速、批量队列、平台提示（2026-12-20 实现）

- **字幕**：底栏「字幕」按钮。没有字幕轨时直接弹文件框（`sub-add <路径> select`），
  已有字幕轨时弹两项菜单（「选择字幕文件…」/「切换字幕轨 / 关闭」），
  避免"想挂新字幕却被切成关闭"。判断有没有字幕轨用的是
  `track-list/count` + `track-list/N/type`（`sid` 在没字幕时还是 `auto`，不能用它判）。
  另外开了 `sub-auto=fuzzy`、`sub-file-paths=subs;sub;subtitles`、
  `sub-codepage=auto`、字号 46、`sub-pos=88`（不贴底，免得被底栏压住）。
  拖入 `.srt/.ass/.ssa/.vtt/.sub/.lrc` 是挂字幕，不再当换片源。
- **倍速**：下拉 0.5×/0.75×/1×/1.25×/1.5×/2×/3×，`[` `]` 逐档。设置后回读
  `speed` 并打进播放器日志（`播放速度：1.5×`），实测切到 1.5× 后回读确实是 1.5。
- **批量离线增强**：`VideoEnhancePage` 增加「批量加入…」，多选后排队，
  单个完成/失败后自动接下一个，界面显示「队列：第 i / n 个」。
- **平台提示**：`openMpvForCurrentVideo` 的候选池扩到 `<video>.src`、`<source>`、
  `data-src`、以及最近 400 条 `performance` 资源里的 `.m3u8/.mp4/.flv`；
  `src` 是 `blob:` 时改用池里的直链。仍然拿不到时按站点给出原因
  （YouTube/抖音/爱奇艺等 DRM 与 CORS 限制），不再只说"没找到 video"。
- **启动稳定性**：改过 `MpvPlayer.h` 这种头文件签名后，增量编译可能留旧 `.obj`
  导致启动即 0xC0000005。遇到启动崩溃先 `--target clean` 全量重编再判断。
- **启动页参数**：`MEDIAHUB_START_PAGE=2` 启动即停在「AI 视频」页（0=首页），
  方便截图与排查。

### 已确认的功能缺口（2026-12-19 代码审计）

- ~~没有任何字幕功能~~ → 2026-12-20 已补：外挂字幕按钮（文件对话框 + `sub-add`）、
  自动匹配同名字幕（`sub-auto=fuzzy`）、切换/关闭字幕轨、拖入字幕文件即挂载。
- ~~没有倍速播放~~ → 2026-12-20 已补：底栏「倍速」下拉（0.5×–3×）、
  `[` / `]` 逐档调速，改完会把 mpv 回读的 `speed` 打进播放器日志自检。
- ~~不支持批量离线增强~~ → 2026-12-20 已补：「批量加入…」多选视频排队，
  按顺序自动增强，单个失败跳过继续，界面显示「队列：第 i / n 个」。
- ~~快捷键只有 6 个~~ → 2026-12-20 增加到：空格、←/→（±5s）、Shift+←/→（±30s）、
  ↑/↓ 音量、`M` 静音、`[`/`]` 倍速、`C` 字幕轨、`F` 全屏、`Esc` 退出。
  → 后续已升级为**可自定义**（23 个动作，见 §8.6）。
- ~~设置页是占位、AppSettings 没人用~~ → 2026-12-20 已做实（§8.6）。
- ~~没有断点续播~~ → 2026-12-20 已补（§8.6）。
- ~~日志分三个文件、改头文件必须手动 clean~~ → 2026-12-20 统一日志 + `build.ps1` 自动判断（§8.7）。
- ~~直播页是空占位~~ → 2026-12-20 改成平台入口页（B 站/斗鱼/虎牙/YouTube，点一下在
  首页打开）；**完整的直播中心（关注列表、开播提醒、弹幕、录制）仍未做**。
- ~~「AI 实时」和「✦ 画面增强」在界面上分不清~~ → 2026-12-20 老页改名
  「AI 超分预览（实验）」并写明"只做效果预览、不覆盖播放画面"（§5.3）。
- 仍缺：播放列表 UI、下载 / 离线缓存、画中画、
  逐帧 / A-B 循环 / 画面比例 / 字幕样式设置。
- B 站番剧（`/bangumi/play/`）已接 `pgc/player/web/wbi/playurl`（读 `r.result`），
  但**没在登录态下实测过**；其余 MSE + DRM 站点（YouTube/抖音/爱奇艺/腾讯/优酷）
  依然拿不到可交给 mpv 的直链——这条路用「✦ 画面增强」（抓窗口 + shader）绕过去了。

### 平台支持现状（2026-12-20）

| 站点 | 高画质交给 mpv | 画面增强（抓窗口） | 说明 |
| --- | --- | --- | --- |
| B 站投稿 `/video/BV…` | 支持 | 支持 | playurl + DASH 音视频分离 |
| B 站番剧 `/bangumi/play/` | 代码已接，未登录实测 | 支持 | PGC 接口走 `r.result` |
| B 站直播 | 支持（http-flv） | 支持 | `getRoomPlayInfo` |
| 普通直链 mp4/m3u8、本地文件 | 支持 | 支持 | 页面里能抓到 `.m3u8/.mp4/.flv` 就能接管 |
| YouTube | 不支持（拿不到直链） | **支持** | 走窗口捕获增强，见下一节 |
| 抖音 / 快手网页版 | 不支持 | **支持** | 同上；注意 4K/60fps 源会被抓帧帧率限制 |
| 爱奇艺 / 腾讯视频 / 优酷 / 芒果 / Netflix | 不支持 | **支持** | 同上（DRM 只挡解码，不挡画面） |

### 网页画面增强：抓窗口 + shader（2026-12-20 实现）

给「拿不到能交给 mpv 的直链」的站点用（YouTube、抖音、爱奇艺这类 MSE + DRM）。
工具栏「✦ 画面增强」开关，链路是：

1. 页面脚本取面积最大的 `<video>` 的 `getBoundingClientRect()`，换算成主窗口里的物理像素矩形；
2. `WindowCapture`（Windows.Graphics.Capture + D3D11）抓主窗口内容，裁出这块矩形，
   BGRA 转 RGB24；
3. 帧塞进一条只读自定义流（`mediahub-live://`，mpv 的 demuxer 线程阻塞读），
   队列只留 2 帧，宁可丢帧也不让延迟堆积；
4. 独立的内嵌 mpv 实例走 libplacebo + Anime4K（Clamp_Highlights + Restore_CNN_M，
   区域宽度 ≤1280 时再加 Upscale_CNN_x2_M）把帧画出来；
5. 结果显示在一个**独立的顶层窗口**里，位置钉在网页视频原位，置顶、不抢焦点、
   鼠标穿透（`WS_EX_TRANSPARENT`），声音仍由网页播，所以不用暂停原视频。

两个必须记住的坑：

- **覆盖层不能是网页控件的子窗口**。WGC 抓的是窗口自己合成出来的内容，子窗口在同一
  HWND 树里，会被一起抓回去，每帧重复锐化，几十帧后画面就糊成一团黑。
  做成独立顶层窗口就没这个问题（实测对比图见 `%TEMP%\live_compare.png`）。
- **`SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)` 不能用在这里**。它确实能让
  窗口不出现在捕获里，但被抓到的区域是**纯黑**，而不是"窗户后面的画面"，等于把源也遮了。

实测数据（本机，1124×500 区域，30fps）：3 秒抓到 91 帧、送入 91 帧、丢 4 帧；
mpv 侧 `VO: [gpu-next] 1124x500 rgb24`，`文件已加载=true`。
调试开关：`MEDIAHUB_LIVE_URL`（自动开到某个页面）、`MEDIAHUB_LIVE_DUMP=<png>`
（抓一帧源画面 + `*.overlay.png` 抓增强层自己，用来核对裁剪与是否真的画出来）、
`MEDIAHUB_LIVE_OFF=1`（11 秒后自动关闭，验证关闭路径不崩）、`MEDIAHUB_LIVE_FPS`。

#### 2026-12-20 优化：iframe、帧率自适应、平滑跟随、预热

1. **钻进 iframe 找视频**：`scan()` 递归同源 iframe（最多 3 层），把子文档的 rect 加上
   iframe 自身的偏移；跨域访问 try/catch 掉。以前 YouTube 嵌入页/部分站点的播放器在
   iframe 里，顶层文档找不到 `<video>`，会退化成"整页增强"（等于没对准）。
2. **帧率自适应**：`WindowCapture::probeArrivalFps()` 先抓 700 ms，数真实出帧率；
   ≥45 fps 用 60，否则用 30。设置页里也可以强制 30 / 60。
   实测 30fps 源：采样 32.9 fps → 自动选 30，避免按 60 抓帧白烧一倍 CPU/GPU。
3. **覆盖层跟随 200 ms → 16 ms + 缓动**：距离 >120px 一次到位（拖窗口时跟手），
   否则按 35% 插值（消除 WebView2 重排导致的抖动）。
4. **预热**：mpv 起来之前覆盖层保持隐藏，第一帧推入后才显示，不再先闪 0.5 秒纯黑。
5. **坐标换算抽成 `Realtime/ViewportMap.h`**，可以被单测覆盖（算错一格增强层就盖歪）。

#### 2026-12-20 第二轮：显示方式（原位 / 放大 / 伪全屏）

覆盖层不再只能 1:1 盖在原位。设置页「画面增强显示方式」或**右键「✦ 画面增强」按钮**
可以切三种：

| 模式 | 覆盖层大小 | 说明 |
|---|---|---|
| 原位 1:1 | = 网页里视频那块矩形 | 默认，最不打扰页面 |
| 放大 1.5 倍 | 视频矩形 ×1.5，居中；超出网页区域等比收回 | 看番时画面更大 |
| 铺满网页区域 | 网页区域里按视频比例放到最大（两边留黑边） | 伪全屏 |

关键点：**抓帧区域始终锁在视频本身那块矩形**（源像素不变），放大完全由 mpv 的
shader 在覆盖层尺寸上完成。所以 1080p 源铺到 1440p 窗口是"真的在更大尺寸上做
Anime4K 重建"，而不是把浏览器先糊一遍的图再拉大。
实测（420×235 的小视频，网页区域 1026×401）：目标矩形 716×401，覆盖层确实放大。
模式改动是热生效的——16 ms 的跟随定时器下一拍就按新矩形对齐，不用重启增强。

### 8.6 设置页 / 快捷键自定义 / 断点续播（2026-12-20）

**设置页**（`Pages/SettingsPage`，左侧「设置」）每项改完立即生效并落盘，没有"应用"按钮：

- 外观：深色 / 浅色主题（同时作用于 WebView2 底色和原生标题栏）；
- AI 增强默认值：图片模型、视频模型（列表来自 `ModelCatalog::installed()`）、
  离线输出高度（自动 / 1080 / 1440 / 2160）、网页增强帧率（自动 / 30 / 60，默认 60）、
  画面增强显示方式（原位 / 放大 1.5 倍 / 铺满网页区域）；
- 播放：断点续播开关 + 清空续播记录；
- 快捷键：浏览器 10 个 + 播放器 13 个动作，双击改键，实时查冲突；
- 存储位置说明（设置 / 续播 / 日志 / 模型目录）。

**快捷键**（`Storage/ShortcutRegistry`）不再写死在事件处理里：

- 每个动作有稳定 id（如 `browser.newTab`），默认键在代码里，用户改的键写
  `HKCU\Software\MediaHub\shortcuts`；
- `MainWindow::handleGlobalShortcut()` 和 `MpvPlayerWindow::keyPressEvent()` 都按 id 查表匹配，
  所以改完立即生效，不用重启；
- 同组内重键会被拦住并提示"这个键已经给了「xxx」"；清空输入框 = 禁用该快捷键；
- 两组（浏览器 / 播放器）允许重键，因为两个窗口不同时出现。

**断点续播**（`Storage/ResumeStore`）：

- 只对 >2 分钟的视频生效：位置 >15 秒、距结尾 >20 秒才记录，30 天过期；
- 播放中每 2 秒写一次，停止 / 关窗 / 退出再补一次；下次打开自动跳到上次位置，
  播放器日志里会写「断点续播：跳到 01:36」；
- 本地文件和在线地址都走同一套（按原始地址算，不是换源后的 CDN 地址）。

实测：`resume200.mp4`（200 秒）→ 播到 96 秒停止 → 再打开，日志 `[ui] 断点续播：跳到 01:36`。

### 8.7 构建脚本 / 统一日志 / 自检测试（2026-12-20）

- **`build.ps1`（仓库根）**：比较最新 `.h` 与最新 `.obj` 的时间戳，头文件更新就自动全量重编，
  从根上避免"新旧混编 → 启动 0xC0000005"这个坑。用法：
  `.build.ps1`、`.build.ps1 -Clean`、`.build.ps1 -Test`。
  **并发数固定为 6**：16 核机器上 Ninja 默认起 32 个 `cl`，全量重编时每个吃 1~2 GB，
  会直接撞 `C1060: 编译器的堆空间不足`（踩过一次，几十个文件一起失败）。
- **统一日志 `%TEMP%\mediahub.log`**：原来是 `mediahub_ui.log` / `mediahub_mpv.log` /
  `mediahub_trt.log` 三份，排查要对着三个时间轴看。现在一份，每行带 tag
  （`[ui ]` / `[mpv]` / `[trt]`），写入是"打开-追加-关闭"，崩溃后已写内容仍在。
  `MEDIAHUB_LOG_RESET=1` 启动时先清空。
- **自检测试 `MediaHubTests`**：控制台程序，覆盖快捷键（默认键 / 改键 / 冲突 / 空键禁用）、
  断点续播（该记、不该记、开关、清空）、坐标换算（等比、裁剪、无效视口、可用性阈值），
  共 55 项检查。测试把设置写到临时目录（`MEDIAHUB_SETTINGS_DIR`），不碰真实注册表。

```powershell
.\build.ps1 -Test
# [快捷键] [断点续播] [坐标换算]
# 55 项检查，0 项失败
```

### 8.8 高画质窗口自绘标题栏 / 首页使用说明 / 接管时暂停网页（2026-12-20）

**自绘标题栏**：`MpvPlayerWindow` 之前用系统标题栏，深色主题下它一直是浅色的
（`DwmSetWindowAttribute(20)` 读回来是 `1`，但屏幕上仍是白条，主窗口却正常）。
不再跟 DWM 较劲，直接 `Qt::FramelessWindowHint` + 自绘 32px 深色标题条：

- 标题文字 + 最小化 / 最大化 / 关闭三个按钮，颜色跟主题（`#14161c` / `#f6f7fa`）；
- 拖动 = `QWindow::startSystemMove()`（吸附、跨屏都交给系统）；双击标题条 = 最大化 / 还原；
- 无边框会丢掉缩放边，所以在 `nativeEvent` 里处理 `WM_NCHITTEST`，把四边四角
  按 6 DIP 的宽度判回 `HTLEFT/HTTOPLEFT/...`；
- 全屏时整条隐藏，`layoutOverlays()` 里用 `captionHeight` 把片源栏和画面整体下移。

**首页下方面板改成「使用说明」**：原来只有"面板区 / 拖动分隔条"两行。现在是
标题 + 三个快捷按钮（✦ 画面增强 / ⛶ 高画质 / 设置）+ 四条说明（播网页视频、
拿不到直链怎么办、能给直链怎么办、想要真超分去哪），全屏时同样让位。

**高画质接管时不再有"两份画面"**：点「⛶ 高画质」会先关掉正在跑的「✦ 画面增强」
（日志/状态栏会写"已关闭画面增强，改由高画质窗口接管"），并暂停 + 静音网页 `<video>`；
B 站这类站点换源后会自动再起播，所以在 0.7 秒 / 1.8 秒各补一次暂停 + 静音。

### 8.9 画面增强黑块 / 两个增强按钮同步（2026-12-20 晚）

**黑块根因**：`LiveEnhanceOverlay` 把 mpv 直接嵌在**顶层**窗口上，而这个窗口带
`Qt::Tool | FramelessWindowHint | WindowStaysOnTopHint | WindowTransparentForInput`
（即 `WS_EX_TRANSPARENT` / layered），D3D 交换链在这种窗口上建不起来：

```
[mpv] Failed to query swap chain's output information
```

mpv 一帧都出不来，用户看到的就是覆盖层那句 `background: black` —— 一块和视频等大的纯黑矩形
（实测用户截图里黑块 835×469，正好等于日志里的裁剪 834×468，确认是覆盖层不是高画质窗口）。

**修法**：在覆盖层里垫一个**普通子窗口** `mpvHost_` 当渲染宿主（`WA_NativeWindow`，
跟覆盖层同尺寸，`resizeEvent` 里同步），mpv 的 `--wid` 改成嵌这个子窗口。
顶层窗口的特殊样式就影响不到交换链了。

实测（`MEDIAHUB_LIVE_URL=livesmall.html` 自动开启增强）：

```
[WGC] 开始捕获，窗口内容 2560 x 1380 ，裁剪 QRect(709,498 834x468)
[mpv] VO: [gpu-next] 524x294 rgb24
[LIVE] 524x294 @ 60fps · 抓 92 帧 · 送 92 · 丢 6
```

再 `PrintWindow` 抓覆盖层窗口，像素是真实画面（粉/肤色），不再是 `0,0,0`；
日志里也没有 swap chain 报错。

**两个「画面增强」按钮同步**：工具栏那个和首页下方面板那个现在共用一份状态：
`MainWindow::refreshLiveEnhanceButtons()` 以 `liveOverlay != nullptr` 为唯一真相，
开启 / 关闭 / 启动失败 / 被高画质接管时都会同时刷新两个按钮，
下方面板那个按钮还会显示「✦ 画面增强（已开）」并变绿（`GhostButton:checked` 深浅两套样式）。

### 8.10 「访问」按钮隐形 / 抖音直播入口（2026-12-22 晚）

**现象**：浅色主题下工具栏「访问」只剩一团几乎看不见的白字，深色主题下也没有蓝色底。

**根因**：QSS 层叠优先级算错了。`QPushButton#PrimaryButton` 是「1 个 id + 1 个元素」，
而 `QWidget#Toolbar QPushButton` 是「1 个 id + 2 个元素」，后者的元素计数更高，
所以工具条那条「按钮给实色底」把主按钮的 `#5865f2` 蓝底盖掉了；而 `color: white`
没被覆盖 —— 结果就是白字落在 `#f4f5f8` 上，等于隐形。

**修法**：给工具条里的主按钮/描边按钮再叠一层带工具条前缀的规则，
元素计数变成 3，重新压过去（深浅两套都加）：

```css
QWidget#Toolbar QPushButton#PrimaryButton { background-color: #5865f2; color: white; }
QWidget#Toolbar QPushButton#GhostButton   { background-color: #ffffff; border: 1px solid #d7dce6; }
```

验证：`PrintWindow` 抓窗口后数蓝色像素，修复前工具栏区域 0 个 `#5865f2`，
修复后「访问」是一整块 88×34 的蓝底白字。

**顺带**：

- 非首页时地址栏一整套控件都会隐藏，只剩主题按钮飘在左上角像飞出来的图标；
  现在「☀ / ☾」也跟着 `isHomePage` 一起隐藏（换主题去「设置 → 外观」）。
- 直播页加了「抖音直播」入口（`https://live.douyin.com/`），
  备注写明只能窗口捕获增强、登录网页版才有推荐流。

### 8.11 画面增强跟网页视频重新对齐 / 全屏黑块（2026-12-22 深夜）

**现象**：开着「画面增强」滚动页面、或者切网页全屏之后，增强层和网页视频错开；
严重时窗口左上角出现一块纯黑。

**根因**：`toggleLiveEnhance()` 里「视频矩形」和「WGC 裁剪区」都是一次性快照——
JS 只问了一次，之后就锁死了。页面一动，覆盖层还按旧坐标摆，抓帧还抓旧区域；
裁剪区一旦落到窗口内容之外，WGC 送不出帧，mpv 就露一块黑（= 那块黑块）。
另外还有一条隐藏的坑：原来「找不到可用矩形」时无条件退化成"整页增强"，
而`视频滚出视口`这一瞬间正好量不出可用矩形，于是目标突然变成整个网页控件，
覆盖层就地膨胀成盖满屏幕的大块。

**现在的做法**（`MainWindow::resyncLiveEnhanceGeometry`，挂在 16ms 的跟随定时器里）：

- 每 20 轮（约 0.3 秒）问一次页面里的视频矩形；主窗口尺寸一变立刻重算。
- 视频**整块在视口里**才算数：不在（滚出 / 只剩半截 / 正在切全屏）就把覆盖层收起来，
  抓帧会话留着，回到画面里自动接着盖，不去碰"整页增强"。
- 只是挪位置（尺寸没变）→ 只 `WindowCapture::setCrop()` 改裁剪区，**不重启会话**，
  不黑屏、不掉帧。
- 尺寸真变了（滚到底 / 切全屏 / 窗口最大化）→ WGC 的捕获项尺寸和 mpv 的 rawvideo
  尺寸都是起会话时定死的，只能就地 `startEnhance()` 重建；但**连续两次量到同一个矩形
  才动手**，否则滚动动画期间会变成每 0.3 秒重建一次 mpv（实测画面狂闪、帧率掉到底）。
- 异步回调带代次号（`liveGen`），关掉/重开增强后迟到的结果直接丢弃。

**验证**（本机 2560×1440 / 125% 缩放，Release）：

- 每帧滚 1px 的最坏情况（`requestAnimationFrame` 连续滚动 260px 来回 30 秒）：
  `重启次数=0`，`只改裁剪=37` 次，裁剪区跟着页面 1:1 平移，无黑块。
- 静态页 / B 站视频页按 F11 进全屏：只重启一次（`抓 1788x1004`），
  覆盖层落在视频区域内，没有黑块。
- 自检 60 项 0 失败（新增 `cssRectToWidgetRaw` / `fitsInside` 的 5 项断言：
  滚出视口保留原始尺寸、半截露出不算完整可见、贴边容 2px 误差）。

**顺带修**：`ViewportMap` 拆出 `cssRectToWidgetRaw()`（不裁剪）——
裁剪版会把滚出视口的视频裁成 800×90 这种窄条，拿它当增强目标画面会被压扁。

### 8.12 高画质窗口右上角按钮重做 / 画面增强改成页面事件驱动（2026-12-23 凌晨）

**现象**（用户两处反馈）：

1. 高画质窗口「右上角的全屏最小化没做好」：最大化之后再点同一颗按钮**还原不回去**
   （窗口停在 `0,0 2560x1380`）；从最大化进全屏、Esc 出来会**丢掉最大化状态**；
   右上角压根**没有全屏按钮**；按钮字形是 `— □ ✕` 三个字符，字号/基线跟着样式表飘。
2. 网页「画面增强」**鼠标滚动时延迟跟不上**：覆盖层像贴在后面慢慢挪。

**按钮部分**（`Pages/MpvPlayerWindow`）：

- 标题栏右侧现在是四颗按钮：最小化 / 最大化-还原 / 全屏 / 关闭，都走
  `MpvPlayerWindow::updateCaptionIcons()` 画的图标。
  图标优先用 Windows 自带的 `Segoe MDL2 Assets`（`E921 E922 E923 E740 E73F E8BB`），
  和系统窗口按钮同一个字形；字体不存在时退回 QPainter 线框，两条路都在 125% 缩放下清晰。
  最大化后图标自动变成「还原」，全屏时变成「退出全屏」，底栏那颗"全屏"文字也跟着改名。
- **还原不回去的根因**：这是无边框 `QDialog`，`showNormal()` 对它不生效（Win32 的
  SW_RESTORE 不认，rect 一点都不动）。改成自己记住「最大化之前的几何」
  （`m_normalGeometry`），还原时 `showNormal()` + `setGeometry()` 兜底。
- **丢最大化状态**：`setFullscreenMode()` 进全屏前记 `m_wasMaximizedBeforeFullscreen`，
  Esc 退出时按它 `showMaximized()` 回去，不再无脑 `showNormal()`。
- 双击标题栏：全屏时退回窗口，否则最大化/还原；`changeEvent` 里盯
  `WindowStateChange` 刷图标（系统吸附、Win+↑ 也算）。

**跟手部分**（`MainWindow`）：

- 新增常驻页面脚本 `liveGeometryScript()`（首行键 `// mh-script: live-geometry`）：
  监听 `scroll`（捕获阶段，含内层容器）/`wheel`/`resize`/`ResizeObserver`/`MutationObserver`，
  用 `requestAnimationFrame` 节流，把 `{mh:'vrect',x,y,w,h,iw,ih}` 通过
  `window.chrome.webview.postMessage` 推给宿主；内容不变不发（自己按 JSON 串去重）。
- `WebViewWidget` 加了多监听者：`addWebMessageListener()` / `removeWebMessageListener()`。
  原来 `webMessageCallback_` 只有一个位置，`FrameGrabber`（AI 超分预览取帧）占着，
  画面增强再 `setWebMessageCallback` 会把它踢掉。
- C++ 侧：`onLiveGeometryMessage()` → `applyLiveVideoRect()`（和 0.3 秒轮询共用的落地函数），
  位置一变就 `WindowCapture::setCrop()` 或重建会话；落位后**立刻**调
  `syncLiveOverlayPosition()` 摆窗口，不等下一个 16ms tick。
- **去掉了位置缓动插值**：原来"距离近就按 0.35 插值"，连续位移时每次只走三分之一，
  覆盖层永远落在后面——这正是用户说的"延迟跟不上"。现在只在真的变了才 `setGeometry()`。
- 文档脚本只对**之后新建的文档**生效，所以装完还要对当前文档 `executeScript()` 一次
  （脚本里有 `window.__mhGeomHook` 防重）。
- 轮询保留做兜底（跨域 iframe 拿不到事件），并顺手补装脚本（换标签页时会重装）。
- 自检指标：`[LIVE] 跟手统计：近 2 秒覆盖层最大偏移 N 逻辑px`（相位放在 tick%120==7，
  因为整 20 轮那一刻正好在跑 resync、busy 早退，放 0 永远打不出来）。

**实测**（本机 2560×1440 / 125%，ninja-rel Release）：

| 动作 | 结果 |
| --- | --- |
| 点最大化 | `rect=(0,0 2560x1380)`，zoomed=True |
| 再点同一点 | `rect=(375,225 2000x1125)`，zoomed=False（还原成功） |
| 点全屏按钮 | `rect=(0,0 2560x1440)` |
| Esc 退出 | 回到进入前的窗口尺寸 |
| 最大化 → F → Esc | `rect=(0,0 2560x1380)`，zoomed=True（最大化状态保住） |
| 点最小化 | iconic=True，rect 落到 -32000 |
| 跟手（页面里 `requestAnimationFrame` 连续平移 ±26px） | 稳态最大偏移 **2~3 逻辑px**，全程 0 次会话重建 |

**测试钩子**：`MEDIAHUB_MPV_AUTOTEST_POS=x,y`（把自动测试窗口钉在主屏固定位置，
否则 Qt 会摆到副屏负坐标上，自动点击坐标全歪）、`MEDIAHUB_MPV_AUTOTEST_SECS=秒`
（自动退出时间，默认 15 秒；点按钮测试要拉长）。

### 8.13 实时字幕（高画质窗 / 直播 / 2026-12-23）

需求是"高画质窗播直播或流的时候，把正在说的话变成字幕显示在画面上"。
做法是**独立的识别进程 + mpv 外挂 ASS**，不是网页覆盖层，也不依赖片源自带字幕。

**为什么必须独立进程**
主程序里已经链进一份 onnxruntime 1.24（Real-ESRGAN 用），
sherpa-onnx 2.0.4 要的是 1.28，两者同名 DLL 不能共存。
在 `MediaHub.exe` 里 `LoadLibraryEx` 加 `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR`
想隔离也挡不住：Windows 加载器按基名复用已加载模块，实测
`SherpaOnnxCreateOnlineRecognizer` 直接卡死 20 秒以上不返回。
所以识别放在 `asr\MediaHubAsr.exe` 里跑，**它必须待在 `asr\` 子目录**
（主目录那份 1.24 会被它当成自己的 ORT，报
`requested API version [28] is not available ... ORT 1.24.4` 然后 0xC0000005 崩掉）。

**链路**
1. 主程序把自己 PID 通过 `--pid` 传给 `MediaHubAsr.exe`，助手用 Win10 20H1 起的
   **进程环回**（`ActivateAudioInterfaceAsync` + `VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`，
   `PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE`）**只抓 MediaHub 自己进程树的音频**，
   系统里别的声音（浏览器、音乐、聊天提示音）不会混进来。libmpv 在同一进程里渲染音频，
   所以抓自己进程树正好。拿到的是设备混音格式（实测 48000 Hz / 2ch / 32bit float），
   再三点均值低通 + 线性插值重采样到 16k 单声道 float。
   老系统（1703~1909）没有进程环回，`OpenProcess` 失败时自动退回设备环回并打印
   "进程环回用不了，退回默认扬声器环回"，功能仍可用，只是会连别的声音一起识别。
2. 流式 zipformer 逐块解码（实测均 20~35ms/块、峰 80ms 左右，4 线程 CPU），
   出字比声音晚约 0.4~0.6 秒；模型加载（160MB）冷启动约 2~9 秒。
3. 识别结果写 `%TEMP%\mediahub_live_sub.ass`：**屏幕上永远只留一句**，
   正在说的这句优先，说完才换成上一句的定稿；换行交给 libass
   （`WrapStyle 0` + 左右 Margin 190，自己按 26 字硬切会把"识别"切碎）。
4. 主程序每 150ms 比一次文件的大小+修改时间，变了就 `sub-reload`；
   首次出现才 `sub-add ... select 实时字幕`。**只挂一次**，重复 sub-add 会叠出两层字。

**入口**
高画质窗底栏、「字幕」按钮右边那颗可勾选的「实时字幕」。开启→拉起子进程，
关闭/关窗/切源→先 kill 子进程再摘字幕轨（关窗时先把成员指针挪开再
`waitForFinished`，否则 finished 回调和清理逻辑打架，主程序退不掉）。

**实测数据**
- 识别准确率：合成语音整句输出与参考文本逐字一致（无标点）。
- 时基：`音频 4.98s / 墙钟 5.00s`，长时间跑不累积漂移（早期看到的"落后 4 秒"
  是一次性的启动延迟：模型加载 + 开关字幕比开播晚，不是丢包）。
- 画面：1280x720 窗口里 54 号雅黑、白字黑边、底部居中，长句一行铺满仍可读。
- 隔离性（进程环回）：MediaHub 播自己的测试视频、同时另起一个进程循环播放完全不同的整句，
  字幕里只出现 MediaHub 自己的话（截图 `testdata/live_sub_isolation.png`），干扰内容一个字都没进来。
  反向对照：把目标换成一个只 `Start-Sleep`、不出声的进程，状态行 `峰值 0.000`、`定稿 0 句`，
  字幕文件只剩"正在听取声音…"占位 —— 说明过滤是按进程树生效的，不是碰巧没听到。
- 静音提示：状态行 `峰值 0.000` 连续出现即提示"没听到声音，检查系统输出设备音量和静音"。
  峰值统计的是**每段上报区间内的最大值**、上报后清零（早期取最后一块样本，正好压在 320ms
  静音块上会误报 0）。这台机器两个播放设备默认都是 0% + 静音，不提示的话只会被当成功能坏了；
  注意进程环回抓的是进程内的流，端点静音不一定截得住，提示里同时给了设备音量这一项。
- 容积/精度：合成语音整句识别有个别字错（"实时"→"直十"、"我们"→"懂"），
  int8 量化模型 + 16k 重采样的固有损失，换 fp32 模型或加 VAD 预热可改善。

**依赖与路径（都在项目里，打包时一起带）**
- 运行库：`third_party/sherpa-onnx/bin/`（sherpa 三个 DLL + 自带 onnxruntime 1.28 + 自造导入库）。
  构建时 POST_BUILD 复制到 `<exe>/asr/`，和 `MediaHubAsr.exe` 同目录。
- 模型：`models/asr/streaming-zipformer-zh-int8-2025-06-30/`
  （encoder.int8 153.7MB + decoder 4.9MB + joiner.int8 1.0MB + tokens.txt，合计约 160MB）。
- 运行时按 `exe` → `exe/..` → `exe/../..` → `exe/../../../..` 逐级找 `asr/MediaHubAsr.exe`
  和 `models/asr/...`，打包成安装目录也能用。
- 命令行：`--model <dir>`、`--ass <path>`、`--pid N`（>0 走进程环回，只抓该进程树；主程序传自己 PID）、
  `--list`（列活动设备+音量+静音标记）、`--device N`（强制走设备环回）、
  `--setvol N`（排障用，改默认设备音量，用完记得调回 0）、
  `--wav <file>`（按实时速度喂文件，离线验识别）。
- 链接库：`ole32 propsys mmdevapi`（`ActivateAudioInterfaceAsync` 在 mmdevapi.lib 里，漏了会 LNK2019）。

**已知限制**
- 进程环回需要 Win10 20H1（build 19041）以上；老系统自动回落成整机混音。
- 模型加载期间不出字，界面只有"正在听取声音…"占位。
- 字幕字体/字号/位置目前写死在 ASS 里（雅黑 54、底部居中、MarginV 60），还没接到设置页。

### 8.14 字幕按钮改名 / 全屏缩放不再反复重建（2026-12-24）

**现象（用户反馈）**

1. 「高画质模式点字幕，还是打开本地文件」——想开实时听写，结果弹的是选字幕文件的对话框。
2. 画面增强「全屏和缩小时还是会有黑屏卡顿」，而且「部分网站用不了」。
3. 顶部两颗按钮「不统一」。

**字幕按钮**（`Pages/MpvPlayerWindow`）

底栏一直是两颗：`字幕`（挂本地 srt/ass/vtt，没挂就弹文件框）和 `实时字幕`（听写开关）。
两颗只差两个字，被当成同一个功能。现在把前一颗改名为 **`本地字幕`**，tooltip 里直接写明
「要让程序自己听写画面里的说话 → 用右边那颗实时字幕」，并把轮换提示里的旧名字同步改掉。

**全屏 / 缩放的黑屏卡顿**（`MainWindow::applyLiveVideoRect`）

根因是尺寸变化的去抖有一条豁免：`forceRestart`（窗口最大化 / 全屏 / 拉伸）**跳过稳定判定立即重建**。
全屏过渡有 200~300ms 动画，这期间每轮 16ms tick 都满足 `size() != liveMainSize`，
于是连续重建十几条 mpv + WGC 会话：画面一闪一黑、帧率掉到底。
现在这条豁免删掉了，**所有尺寸变化都要求同一个矩形稳住 90ms 才重启**；动画期间矩形一直在变、
计时不断重置，动画一结束只重启一次。另外：

- 重启前的 `hide()` 从「resync 一开始」挪到「真正 startEnhance 之前」，
  否则整段全屏动画都在露未增强的原画。
- 显示门槛从「管道里有帧」改成 `readyToShow()` = 有帧 **且** mpv 的 `vo-configured` 为真，
  避免「帧到了、交换链没建好」时露出一块纯黑。

**实测**（`MEDIAHUB_LIVE_URL` + `MEDIAHUB_LIVE_STRESS=1`，本地 960x540 测试图案页，60fps）

| 动作 | 改前 | 改后 |
| --- | --- | --- |
| 进全屏 1280x800 → 2048x1152 | 连续重建 9 次 | 重建 1 次（抓 1198x674） |
| 退全屏 → 1280x800 | 连续重建 8 次 | 重建 1 次（抓 1154x400） |
| 缩到 1000x700 | 连续重建 7 次 | 重建 1 次（抓 840x300） |

三段动作里 `[LIVE] resync` 各只有一行，抓帧/送帧 92/92、丢 11（60fps 下正常）。

**部分网站用不了**（`resyncLiveEnhanceGeometry`）

以前量不到视频矩形就静默 return，用户只看到错位或一块黑。现在连续 4 次量不到就在状态栏
说明原因并给出出路：「跨域 iframe / 受保护内容 / canvas 渲染，画面增强用不了，请改用高画质」。
这三类本来就是抓窗口方案的硬边界（脚本进不去 iframe、DRM 抓到黑图、canvas 没有 video 元素）。

**顶部按钮统一**（`Mainwindow`）

`⛶ 高画质` 原来是 `setFixedWidth(86)`，`✦ 画面增强` 是 96，并排差 10px 最刺眼；现在都是 96，
「已开」状态由 `QPushButton:checked` 的样式表高亮统一表达（首页那颗引导按钮仍保留文字后缀）。

### 8.15 下方面板按高度分级 / 网页窗口跟随主窗口（2026-12-24 晚）

**现象**：窗口拉到 1024x600 这种尺寸，首页底部那条「使用说明」照样铺四行，
把网页区挤成一条缝，三颗功能按钮（画面增强 / 高画质 / 设置）被挤得看不见。

**做法**（`MainWindow::updateLowerPanelLayout`）

- 面板最多占可用高度的 **三成**；四条说明按当前宽度算 `heightForWidth`
  （都开了 wordWrap，窄窗口会多占两行），**装不下就整块藏起来，只留按钮行**。
- 面板高度按"刚好放下可见内容"重分配：说明藏掉时收到 58px，说明要显示时展开到
  `58 + 说明高度`。原来只在藏的时候收，要显示的时候却不涨——实测会出现
  "文字被压成 0 高、按钮被挤成三个空框"。
- 用户手动拖分隔条时**不改他拖出来的尺寸**（`allowResize=false`），只更新说明的显隐。

**顺带修的**：WebView2 是原生子窗口，主窗口缩放时它不会自己缩，
会保持旧尺寸盖住下方面板（表现为网页把「使用说明」遮死）。
`MainWindow::eventFilter` 里监听自己的 `QEvent::Resize`，0ms 和 50ms 各补一次
所有标签页的 `updateBounds()`。

**实测**（`MEDIAHUB_UI_SIZE` + `MEDIAHUB_UI_SHOT` 两个新钩子，Qt 自己 `grab()` 取证）

| 窗口 | 判定 | 结果 |
| --- | --- | --- |
| 1024x600 | 可用 363px，上限 108，说明要 121 | 只显示按钮行，面板 58px，网页区 295px |
| 1400x900 | 可用 663px，上限 198，说明要 121 | 说明全显示，面板 179px，网页区 474px |

截图：`testdata/panel_1024_600.png`、`testdata/panel_1400_900.png`
（`grab()` 抓不到 WebView2 原生层，网页区是空白，但下方面板是 Qt 控件，能看到真实布局）。

> 取证注意：用 Win32 `MoveWindow` 改窗口尺寸时 Qt 控件不会重排，
> PrintWindow 抓出来是"大布局被裁切"的假象。要看真实布局必须走 Qt 自己的 `resize()`
> （`MEDIAHUB_UI_SIZE`），或者直接 `grab()`。

### 待清理

- 已删除：`third_party/onnxruntime_old_nonstandard/`（旧非官方 ORT 包）、
  `third_party/WebView2.nupkg`、`third_party/WebView2.zip`（解包目录已验证完整）。
- `.gitignore` 已补：`out/`、`developer.paths.cmake`、`*.user`、`*.onnx`。
- `MediaHub\out\build\` 是误生成在源码目录里的构建残留（只有日志与测试截图，没有 exe），
  可整体删除；正式产物在仓库根 `out\build\ninja-rel\` 与 `out\build\x64-release\`，两者不要混用。
- 仓库根散落的 `01~09` 测试图与 `testdata` 视频建议后续收进 `testdata\`，避免与源码平级。

---

## 9. 调试技巧

- **GUI 程序没有控制台**时 `qDebug` 默认不输出。要看到 AI 日志：
  ```cmd
  set QT_FORCE_STDERR_LOGGING=1&& MediaHubImageTest.exe in.png out.png --device gpu
  ```
- 想看 ORT 把哪些算子放到了 GPU：把 `SessionOptions` 日志级别调到 VERBOSE，
  日志里应有 `All nodes placed on [DmlExecutionProvider]`。
- 更换 `third_party` 下的二进制后，CMake 的 `copy_if_different` 可能因时间戳而不覆盖，
  必要时先删除目标目录里的旧 DLL。
- 本项目所有 `.cpp/.h` 都带 UTF-8 BOM（MSVC 识别中文字面量需要）。
  **用新工具生成源文件后请检查 BOM，否则中文字符串会被按 GBK 解析。**
- **实时增强排查**：
  1. 先看「AI 超分预览」页底部日志有没有 `已开始取帧`；没有就是取帧失败（多半是页面没有 `<video>`）。
  2. 叠加层是 `document.documentElement` 下 id 为 `__mhEnhancedOverlay` 的 canvas。
     画布存在但看不见，优先检查 `visibility` / `display` 与 `z-index`。
  3. 取帧报 SecurityError 说明视频跨域且未带 CORS，canvas 被污染，这个站点无法取帧。
  4. 性能看状态行的「每帧 N ms」；改「输入高度上限」是最有效的调节手段，tile 只影响显存。
- **高画质播放排查**：
  1. 所有日志（`[ui]` / `[mpv]` / `[trt]`）现在都在 `%TEMP%\mediahub.log` 一个文件里，
     进程崩了先看最后一行；窗口里那块日志区是同样的内容。
  2. 统计栏重点看三项：`VO 已建立/未建立`（未建立 = 解码了但没画出来）、
     `解码 d3d11va`（`--` 或 `no` = 回落到软解，性能会差一个数量级）、`丢帧`。
  3. `mpv glsl-shaders = ...` 是直接从 mpv 读回来的列表，能确认 shader 真的挂上了；
     挂上了但画面没变化，多半是 `AutoDownscalePre` 生效（源分辨率≈输出，本来就不该放大）。
  4. 想让程序自己复现，不用手点：设置环境变量后启动 exe 即可（不影响正常启动）：
     ```cmd
     set MEDIAHUB_MPV_AUTOTEST=D:\path\to\video.mp4
     set MEDIAHUB_MPV_AUTOTEST_SHADER=2        :: 0 关 / 1 真人实拍 / 2 自动 / 3 S / 4 M / 5 VL / 6 只放大 / 7 只修线
     set MEDIAHUB_MPV_AUTOTEST_SEQ=4000:stop,5000:play,6000:shader1
     MediaHub.exe
     ```
     它支持的动作：`stop` / `play` / `shader<N>`（0–7）/ `seek<秒>` / `audio`，
     例如 `1500:seek30,3000:audio,4500:seek90`。
     它会直接开高画质窗口播这个片源，每 2 秒把统计栏写进
     `%TEMP%\mediahub_autotest.log`，15 秒后自动退出——用来做回归比手点可靠。
  5. 构建后立刻启动容易崩（`Qt6Core.dll` 访问冲突）：那是 `windeployqt` 还在覆盖 Qt DLL
     时的竞态，等构建脚本完全结束再启动即可，不是程序 bug。
- **B 站解析排查**：
  1. 日志里会打出「已拿到 DASH 流：1920×1080 25fps · 高清 1080P」和「已带 Cookie（N 项）」。
     Cookie 是 `0 项` 说明 WebView2 里没登录，清晰度会被压到 480P 以下。
  2. 失败时会打「取 B 站播放地址失败：<code> <message>」和接口原始返回。
     `-101` / `-400` 一般是未登录或 Cookie 过期，`-352` 是风控。
  3. 画面能出但没声音，先看统计栏的「音频」是不是 `无`：`无` 说明 `audio-file`
     没生效或音频直链被 CDN 拒了，换一个音轨地址试。
  4. 直链有 `deadline` 时效，放着不动两小时后会 403，重新点一次「⛶ 高画质」即可。
- **NVENC 排查**：日志里 `[MediaHub/AI] 选择编码器：h264_nvenc（请求=auto，NVENC=可用）`
  是正常的；`NVENC=不可用` 会紧跟一行探测失败原因（退出码 + ffmpeg stderr）。
  手动验证命令在 `FfmpegEncoders::probeCommand()`，可以直接复制到 cmd 里跑。

---

## 10. 许可证

- Qt 6：LGPLv3 / 商业许可（需遵守 LGPL 动态链接要求）。
- ONNX Runtime：MIT。
- DirectML：MIT（`Microsoft.AI.DirectML` 包）。
- WebView2 SDK：Microsoft 许可条款。
- Real-ESRGAN 模型：**待核实**，见 §3.3。

## 8.16 画面增强在抖音这类推荐流上「点了没反应」

现象：打开 douyin.com 的推荐页，点「✦ 画面增强」没有任何反应；日志里是
`[LIVE] 页面 rect 160 -577 1567.2 573`、`[LIVE] 页面 rect 0 -689 1795.2 641`
这类记录，矩形上边界是负数。

原因一：选错了 <video>。抖音推荐流是一屏一个视频的竖向流，滚到下一个视频时
上一个视频的 <video> 还留在 DOM 里。原来只按「面积最大」挑，两个视频面积一样大时
取到的是先出现的那个（已经滚到视口上方的那个），量出来的 rect 自然全是负数。
现在改成「视口内可见面积优先」：score = 可见面积 x 1000 + 总面积，可见大的赢。
顺带跳过 64x36 以下的微型 video（实测抖音页面里有个 10x10 的占位元素，
以前会被选中，覆盖层缩成一小格或者直接被判不可用）。

原因二：判定太严。原来要求「视频整块都在视口里」，抖音这种视频比视口还高、
或者滚到只露出大半截的页面永远不满足，覆盖层于是被收起，表现就是没反应。
现在允许部分露出：露出部分宽 >= 96、高 >= 64，且不小于视频面积的 20%，
就按露出部分裁剪增强；不足才收起，并在状态栏提示「先把它滚进来」。

实测（本地可控页面，MEDIAHUB_LIVE_URL + MEDIAHUB_LIVE_DUMP）：

- 视频上边滚出视口 120px：页面 rect `0 -120 1027.2 407.2`，换算后增强矩形
  `QRect(0,0 1026x286)`，抓 `1282x358`，抓/送帧 273/273、丢 0，
  跟手统计「近 2 秒覆盖层最大偏移 0 逻辑px」。
- 视频完全滚出视口（top:-460）：不开增强，状态栏提示先滚回来，不出现整页黑块。
- 两个视频、第二个在视口里：页面 rect 上边界 y=0，即选中视口内那个。
- 覆盖层抓帧留证 testdata\live_scrolled.png.overlay.png，宽高比与裁剪区一致。

注意：改的是 out\build\ninja-rel 这套产物；VS 里的 x64-release 需要另行重编。
## 8.17 顶部「高画质」「画面增强」改成一眼能看出开没开的开关

现象：两颗按钮点下去以后，界面上几乎看不出变化，跟播放器里那颗「画面增强（已开）」
完全不是一个观感。

根因：样式表里虽然有 QPushButton:checked（蓝底），但工具条里有更高优先级的一条
QWidget#Toolbar QPushButton（1 个 id + 2 个元素）把背景色整条盖掉了，
于是 checked 态只剩一个看不见的差异。

改法：

- 新增 QWidget#Toolbar QPushButton#SwitchButton 与 :checked 两条（深色、浅色主题各一份）：
  关着是工具条底 + 1px 细边框，开着是绿底白字加粗 + 亮绿边框。
- 两颗按钮都设 objectName 为 SwitchButton，都做成可勾选；文字带状态：
  「✦ 画面增强」/「✦ 画面增强（已开）」、「⛶ 高画质」/「⛶ 高画质（已开）」。
- 宽度一律按最长文案（带「（已开）」那条）用 QFontMetrics 量，加 32px（左右 padding 10、
  边框 1、余 10），两颗等宽：开关切换时按钮不会忽宽忽窄，也不会把「（已开）」截成省略号。
  宽度在 qApp->setStyleSheet 之后重算一次——早算时 QSS 的 padding 还没生效，量出来偏小。
- 高画质的开关状态取 mpvWindow->isVisible()：用户直接点高画质窗口的 X 关掉，
  按钮也会自己变回关态。另有 400ms 的定时器对齐真实状态，只在真的不一致时才重刷。

实测（MEDIAHUB_UI_SIZE=1400x900 截图）：

- 关态：两颗都是深底细边框，文字「⛶ 高画质」「✦ 画面增强」，等宽。
- 开态：顶部「✦ 画面增强（已开）」绿底白字加粗，下方面板那颗同步变绿，
  状态栏「画面增强：1198x504 @ 60fps · 抓 61 帧 · 送 61 · 丢 7」。
- 截图留证 testdata\toggle_off.png、testdata\toggle_on.png。

顺带加了测试钩子 MEDIAHUB_UI_SHOT_MS=<ms>：MEDIAHUB_UI_SHOT 原来是固定 3200ms 抓图，
抓不到 6 秒后自动开启的增强态；现在可以传 9000 抓到开态。
## 8.18 实时字幕样式接设置页 + 全屏/缩放不再退回原画（2026-12-24 夜）

两件事一起改的，都在同一次构建里验过。

### 8.18.1 字幕字体/字号/底部距离可调

问题：ASS 头是写在识别助手里的 C 字符串常量（Microsoft YaHei / 54 号 / MarginV 60），
设置页根本没有对应项，用户觉得"字幕太小或太大"时无从下手。

改法（三处，一条链路）：

- `tools/AsrProbe/main.cpp`：AssWriter 加 SetStyle(font, size, margin)，ASS 的
  Style 行改成 snprintf 拼装；新增命令行 `--subfont` / `--subsize` / `--submargin`，
  缺省值仍是微软雅黑 54 / 60，行为向后兼容。
- `Storage/AppSettings`：新增 `live/subtitleFont`、`live/subtitleFontSize`（12~200）、
  `live/subtitleMarginBottom`（0~600）三项，带 qBound 夹紧。
- `Pages/SettingsPage`：AI 增强默认值下面新增「实时字幕」卡片（字体下拉 / 字号 / 距画面底部），
  改完立刻落盘；新增回调 `onLiveSubtitleStyleChanged`，主窗口收到后调
  `MpvPlayerWindow::restartLiveSubtitleIfRunning()` 把识别助手重启一次——样式是启动参数，
  不重启就不会生效。
- 样式以 1080 高为基准（PlayResY 1080），libass 会按实际输出尺寸等比缩放，
  所以 4K 源和 720p 源上看起来一致。

自检钩子：`MediaHubAsr.exe --ass <路径> --subfont SimSun --subsize 88 --submargin 120 --selftest-ass`
只写一次 ASS 就退出，不用真的抓声音。实测生成：

    Style: LiveSub,SimSun,88,&H00FFFFFF,&H00FFFFFF,&H00101010,&H80000000,0,0,0,0,100,100,0,0,1,2.6,0,2,190,190,120,1

### 8.18.2 全屏 / 缩放切换不再退回网页原画

问题：增强会话重启那 200~300ms，覆盖层是先 hide、等新会话 vo-configured 再 show，
用户看到的是"闪回网页原画"，观感像黑屏卡顿。

改法：重启前把 mpv **正在送显的那一帧**取出来顶住空窗。

- `Player/MpvPlayer`：绑定 `mpv_command_node` / `mpv_free_node_contents`，新增
  `screenshotRaw()`——发 `screenshot-raw` 命令直接从 vo 拿像素，不走窗口捕获
  （那个时刻 vo 子窗口正要销毁，从窗口抓只会是黑的）。支持 rgb24 / bgr0 / bgra / rgb0。
- `Realtime/LiveEnhanceOverlay::freezeFrame()`：只在 readyToShow() 为真时取帧。
- `MainWindow`：新增冻结帧窗口（无边框、置顶、鼠标穿透、不抢焦点），
  `applyLiveVideoRect` 重启前 `showLiveFreezeFrame(liveOverlay->freezeFrame())`，
  定时器里 `readyToShow` + show 之后 `hideLiveFreezeFrame()`；
  另有 1.5 秒兜底定时器，新会话没起来也不会一直冻着一张图。
  切到别的程序 / 最小化 / 视频滚走 / 停止增强 时一并撤掉（它是置顶窗口，不能浮在别人上面）。

实测（MEDIAHUB_LIVE_URL=抖音推荐流 + MEDIAHUB_LIVE_STRESS=1，1400x900 起）：

- 进入全屏：`冻结帧顶住重启空窗 QSize(1432,630) → QSize(1178,634)`，
  随后 1 次 resync（以前全屏动画期间会连着重启十几次）。
- 退出全屏：`冻结帧 QSize(1472,792) → QSize(328,185)`，同样 1 次 resync。
- 缩到 1000x700：抓 143 → 279 帧持续增长，无重建风暴，进程正常退出（ExitCode 0）。

注：自动化启动时窗口拿不到前台，日志里会有「前台切到别的程序（pid …）→ 覆盖层收起」，
冻结帧也会随之撤掉；手动操作（窗口在前台）不受影响。

### 8.18.3 顺带

- 「下方面板」日志措辞改正：`网页+下方面板总高 561 px，面板上限 168 px，说明文字需要 87 px`，
  原来的「下方面板 561px（上限 168）」看起来像自相矛盾（561 其实是 splitter 总高）。
- 增量编译后启动秒崩（0xC0000374 堆破坏）又踩了一次：删掉
  `out\build\ninja-rel\MediaHub\CMakeFiles\MediaHub.dir` 全量重编即恢复。
  以后改头文件后崩，先做这一步再怀疑代码。
---

## 8.19 高画质窗口按钮统一 + 三种构建都能用实时字幕（2026-12-24 晚，追加）

### 8.19.1 高画质窗口底栏拆两行、开关按钮统一成品牌蓝

问题：底栏把 14 个控件塞在同一行，1500 px 宽时按钮被压到放不下字——
「实时字幕」和它右边的「停止」贴成一串，看起来像一颗叫「实时字幕 停止」的怪按钮；
开关开着也看不出来（半透明胶囊和关闭态几乎一样）。

改法（`Pages/MpvPlayerWindow.cpp`）：

- 控制条拆成两行。第一行放播放链路（播放/暂停、停止、音轨、本地字幕、实时字幕）
  + 右端三个功能键（对比原画、详情、全屏）；第二行放参数链
  （倍速、音量、画质增强、输出、TRT 超分、降噪）。每行宽度需求砍半，按钮不再被压。
- 三颗开关（`objectName = SwitchButton`）样式统一：关闭态半透明胶囊 + 一圈细边；
  打开态 `#5865f2` 品牌蓝底 + 白字加粗（和「播放 / 暂停」同一个蓝），
  浅色主题用 `#4f5bd5`。原来用的绿底在深色底上偏灰，容易被当成没开。
- 文字跟着状态走：`setupSwitch()` 用 `QFontMetrics` 按「基准文案」和「基准 +（已开）」
  里较宽的那个预置 `minimumWidth`，切换时不会把旁边的控件挤来挤去。
  所以打开后按钮显示「实时字幕（已开）」「降噪（已开）」。

取证通道（新增，方便以后自己验 UI）：

- `MpvPlayerWindow::grabChromeForTest(path)`：`show()` 底栏（全屏时它本来靠鼠标
  自动隐藏，抓不到）、`layoutOverlays()`、`QApplication::processEvents()` 后
  `grab().save(path)`，并往日志写一行 `抓窗口图：<路径>（1600x900）`。
- `main.cpp` 钩子 `MEDIAHUB_MPV_UI_SHOT="<毫秒>:<png>"` 到点调它。
  视频区是 mpv 的原生窗口，抓出来是黑的——这是预期的，按钮是 Qt 控件，看得清就够。

实测（`MEDIAHUB_MPV_UI_SHOT`，1600x900）：

- 全关：`播放 / 暂停 停止 音轨 本地字幕 实时字幕` + 右端三个键，第二行
  `倍速 音量 画质增强 输出 自动（跟窗口） TRT 超分 降噪`，没有挤压重叠。
- 开启（`MEDIAHUB_MPV_AUTOTEST_LIVESUB=1` + `_DENOISE=1`）：
  「实时字幕（已开）」「降噪（已开）」蓝底白字，和播放按钮同色系，一眼能分辨。

### 8.19.2 「实时字幕用不了」的真实原因：助手没跟着 exe 走

现象：点「实时字幕」没反应 / 提示启动失败，但 ninja 构建下又是好的。

根因两条，叠在一起：

1. `tools/AsrProbe/CMakeLists.txt` 的 POST_BUILD 拷贝只挂在 `MediaHubAsr` 目标上，
   VS 里点「生成 MediaHub」不会构建那个目标，于是
   `out\build\x64-debug\MediaHub\Debug\` 和 `...\x64-release\MediaHub\Release\`
   下面都没有 `asr\MediaHubAsr.exe`。
2. `MpvPlayerWindow::resDirCandidates` 只向上找 4 级目录，VS 的 exe 比 ninja 深一层，
   就算助手在也够不到仓库根的 `models\asr`。

改法：

- `tools/AsrProbe/CMakeLists.txt`：POST_BUILD 改成
  `copy_directory "$<TARGET_FILE_DIR:MediaHubAsr>" "$<TARGET_FILE_DIR:MediaHub>/asr"`
  （连 sherpa-onnx 三个 dll 一起带走）。
- `MediaHub/CMakeLists.txt`：`add_subdirectory(tools/AsrProbe)` 之后加
  `if(TARGET MediaHubAsr) add_dependencies(MediaHub MediaHubAsr) endif()`。
- `resDirCandidates` 改成循环向上 6 级。

实测（用系统 TTS 合成一段中文语音画面，`zh_speech.mp4`，因为自带的动漫素材没人说话）：

- ninja-rel：`实时字幕：已开启（进程 MediaHubAsr.exe，模型 streaming-zipformer-zh-int8-2025-06-30）`，
  `[asr] 抓取: 进程环回 pid=…`、`峰值 0.536`，`[部分 8.15s] 请确认字幕能够正常显示在`。
- x64-debug：`MediaHub.vcxproj -> …\Debug\MediaHub.exe`，`<exe>\asr\` 与 `Models\` 都在，
  进程 ExitCode 0，峰值 0.537（第一次跑出现过峰值 0.000「没听到声音」，
  是上一次进程刚被杀、环回设备还没放开的偶发，重跑即正常）。
- x64-release：同上，ExitCode 0，峰值 0.529。
- 画面取证：`MEDIAHUB_MPV_AUTOTEST_FRAME`（mpv 自带 `screenshot`，含字幕叠加）截到
  「请确认字幕能够正 …」白字带黑描边，落在画面下方——字幕确实画上去了。

### 8.19.3 数据清理（封装前）

清掉并确认不再生成：

- `%APPDATA%\MediaHub\MediaHub\history.json`（浏览历史）
- `%LOCALAPPDATA%\MediaHub\MediaHub\WebView2\`（约 200 MB：Cookie / 登录态 / 缓存 /
  Local Storage，清掉后各站点都是未登录）
- `HKCU\Software\MediaHub`（QSettings：快捷键、断点续播记录、字幕样式、增强默认值）
- `%TEMP%\mediahub*.log`、`%TEMP%\mediahub_live_sub.ass`

清空后首次启动实测：窗口正常起来、WebView2 初始化成功、标签页只剩默认首页、
侧栏收藏/历史为空、状态栏「登录状态：由网站管理（未检测）」，无报错。

### 8.19.4 三套构建的现状（封装用哪个）

- `out\build\ninja-rel`：开发用，403 MB，含 libmpv / ONNX / Real-ESRGAN 模型 / Anime4K / asr。
- `out\build\x64-debug`：VS 调试用，482 MB；**没有 HEIC 解码**
  （third_party 里 heif.lib 是 Release 版，Debug 的 /MDd 链不上，按配置关掉了），
  读 .heic 会提示「这个构建没有集成 libheif」。
- `out\build\x64-release`：VS Release，306 MB，HEIC 正常，asr 已随构建部署。
  封装发给别人用这个，别用 Debug。
### 8.19.5 窄窗口（940 px 宽）下底栏自动收起小标题

视频区宽度 < 1080 px 时，第二行的「倍速 / 音量 / 画质增强 / 输出」四个小标题隐藏，
下拉框和滑块留着（tooltip 里有同名说明），避免 1024 宽下把「输出」下拉框压变形。
实测把窗口用 MoveWindow 缩到 940x620：两行都整齐，无重叠，退出码 0。

顺带：这轮改头文件（加 m_qualityLabels）后又踩了一次增量编译 0xC0000374，
删 `out\build\ninja-rel\MediaHub\CMakeFiles\MediaHub.dir` 全量重编（34 个目标）即恢复。
---

## 8.20 实时字幕不断句：模型没标点 + 端点检测失效（2026-12-24 深夜）

### 8.20.1 两个原因（都实测过）

**原因一：词表里没有任何标点。**
`models\asr\streaming-zipformer-zh-int8-2025-06-30\tokens.txt` 共 2002 个 token，
逐个匹配 `，。、？！；：` 和半角，命中 0 个。它是纯中文 transducer 声学模型，
只出汉字，所以就算切了句也不会有句号——看起来还是"一长串没断"。

**原因二：sherpa-onnx 的端点规则判不出来。**
我造了一段「一句话 + 2.5 秒纯静音 + 另一句话」的音频（ffmpeg anullsrc 拼的）实测：

```
[部分 4.31s] 中间停了两秒半
[部分 4.95s] 中间停了两秒半这        ← 静音段还在蹦字
[状态] 音频 4.99s / 定稿 0 句 / 峰值 0.205
```

规则本来是 `rule1=2.4s` / `rule2=1.0s` / `rule3=20s`，2.5 秒静音足够撞 rule1，
但 `定稿 0 句`。原因是它判断"静音"靠解码出的 blank token，而这个 int8 模型在
纯静音上会持续产生幻觉 token（那声"这"就是），尾静音计数一直被清零 →
只剩 20 秒的 rule3 强切兜底。所以一整段话会累积成一条，要 20 秒才换行。

### 8.20.2 改法（`tools/AsrProbe/main.cpp`，不走模型端点）

自己看波形能量决定什么时候换句：

- `kQuietPeak = 0.02f`（约 -34 dBFS）、`kQuietHold = 0.80s`：
  连续 0.8 秒低于阈值就当这句说完。0.45 会把句中换气切开、0.6 会吃掉最后一个字，
  0.8 实测尾字完整（"…动画视频"、"…断成新的一句"都对）。
- `kMaxChars = 40`：一句攒到 40 字强切，防止连续说话时一行铺满屏。
- `kMinCommitChars = 3`：短于 3 字不提交。静音段的幻觉字（"这""案""句"）直接丢，
  否则屏幕上会冒出一字一行的碎片。日志里记成 `[丢弃] …碎片：句`。
- 标点：短停顿先补「，」，之后 1.4 秒还没有下文就 `UpgradePunct()` 改成「。」；
  模型端点 / 40 字强切按语境给「，」或「。」。词表没标点，这是唯一能让
  「断句」看得出来的办法。
- 显示层：草稿只有 1 个字时不顶掉上一句（`CharCount(draft_) >= 2` 才优先显示），
  避免"说完了屏幕上只剩一个幻觉字"。

### 8.20.3 实测（`zh_speech.mp4` / `paused.mp4`，三套构建都验过）

```
[断句 1] 音频 5.70s（静音停顿） 今天天气不错我们来看一段动画展视频，
[断句 2] 音频 9.41s（静音停顿） 请确认字幕能够正常显示在，
[断句 3] 音频 10.23s（静音停顿） 二零一，
```

```
[断句 1] 音频 7.42s（静音停顿） 中间停了两秒半这里应该断成新的一句，
[丢弃] 音频 7.73s（静音停顿）碎片：句
```

ASS 最后落在 `Dialogue: …请确认字幕能够正常显示在。`（逗号已升级成句号）。
mpv 自带截图里字幕是「今天天气不错」这样的单句，不再是越滚越长的长串。
x64-release 重编助手后同样断句，ExitCode 0。

### 8.20.4 还没解决 / 边界

- 识别质量本身没变：这个 int8 模型会把"视频"识别成"展视频"、"一句"识别成"一具"，
  断句只是让它"分段可见"，不会让字更准。要更准得换更大的模型或上标点模型
  （sherpa-onnx ct-transformer，约 290 MB，本轮按用户要求没加）。
- 背景音乐很大的片源，能量一直高于阈值，会退化成靠 40 字强切。
- 40 字强切时模型 stream 会 reset，正在说的那半句会丢——所以只当兜底，
  正常靠 0.8 秒停顿断。
---

## 8.21 关掉高画质后把网页播放器的声音还回去

### 8.21.1 之前为什么会哑

点「⛶ 高画质」时，`openMpvForCurrentVideo()` 做的第一件事就是把网页里的
`<video>` 全 pause + muted（不然网页和 mpv 两份声音叠在一起），并且因为
B 站这类站点换源后会自己重新起播，还会在 700 ms / 1800 ms 各补一次。
问题在关闭：高画质窗口关掉后没有任何反向操作，网页就一直静音了，
必须自己手动点一下网页播放器。

### 8.21.2 现在的做法

- `MpvPlayerWindow` 加了一个 `std::function<void()> onDismissed` 回调
  （和项目其它地方一致用回调，没有引入 Qt 信号、也没有加 Q_OBJECT），
  在 `closeAndStop()`（窗口右上角关闭按钮走的路径）和 `closeEvent()`
  （Esc、系统关闭）末尾各调一次。
- `MainWindow::ensureMpvWindow()` 里挂上 `onDismissed = [this]{ restoreWebPlayerAudio(); }`。
- `MainWindow::restoreWebPlayerAudio()`：取消 mute、音量如果是 0 补回 1、
  再 `play()`，并和接管时对称地在 600 ms / 1600 ms 各补一次（站点切码率会再次静音）。
- 只还原**被接管的那一个标签页**：`openMpvForCurrentVideo()` 里记下
  `mpvOriginView`（QPointer）与 `mpvOriginUrl`，恢复前先核对 `currentUrl()`；
  用户中途在同一标签里换了页就跳过，不去动没被我们静音过的页面。
- 处理完立刻清空这两个成员，`closeEvent` 与关闭按钮重复触发时第二次直接返回，
  不会往网页里重复塞脚本。

### 8.21.3 自动化回归（真跑过）

新增钩子 `MEDIAHUB_MPV_AUDIO_TEST=<网页地址>`，页面里要有能自动播放的
`<video>`。它按时间点模拟一遍：3 s 时执行接管脚本，5.5 s 时调
`closeAndStop()`，8 s 时回读网页状态，日志以 `[AUDIO-TEST]` 开头。
测试页：`%TEMP%\mpvui\audio_test.html`，播的是同目录的 `zh_speech.mp4`。

实测日志（Release / ninja-rel，ExitCode 0）：

```
[AUDIO-TEST] 接管后     {"muted":true, "paused":true,  "volume":0.5, "t":0}
[MPV] 恢复网页声音（ 立即 ） 成功 1
[AUDIO-TEST] 关闭即刻   {"muted":false,"paused":false, "volume":0.5, "t":0}
[MPV] 恢复网页声音（ 600ms 补一次 ） 成功 1
[MPV] 恢复网页声音（ 1600ms 补一次 ） 成功 1
[AUDIO-TEST] 关闭后 2.5 秒 {"muted":false,"paused":false,"volume":0.5,"t":2.5}
```

`t` 从 0 走到 2.5 说明不是"取消了静音但没起播"，是真的在播。
音量 0.5 保持不变，没有被重置成 1；三次脚本都命中 1 个 video。
收工关闭主窗口时不再有第二次恢复调用（幂等）。

### 8.21.4 边界

- 只处理 `<video>`。纯 WebAudio / canvas 播放的站点（少数直播站）本来就没被静音，
  关掉高画质后也无需处理。
- 站点如果自己把 `muted` 写进 DOM 属性并且每次切源都重建元素，极端情况下
  恢复会落在旧元素上；这种情况靠 600/1600 ms 两次补刀覆盖，再不行就刷新页面。
---

## 8.22 上标点模型（ct-transformer）——让字幕自己带，。？！

### 8.22.1 为什么

§8.20 的方案只解决了"在哪切句"，没说句子内部怎么办：一长串汉字加个句号，
长句里该停顿的地方空着，读起来还是费劲。识别模型的词表里根本没有标点
（tokens.txt 2002 行零标点），所以标点只能另找一个模型补。

### 8.22.2 用的模型

- `sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12`（CT-Transformer，中英混排）。
- 放 `models/punct/` 下，**int8 版**（`model.int8.onnx`，72 MB）。fp32 版（266 MB）
  也支持，代码会自动回退找它。
- 来源：GitHub release 下载在本机只有 ~20 KB/s（45 分钟），改用 hf-mirror +
  8 段并行 range 下载，72 MB / 73 秒。脚本 `%TEMP%\dl_parts.ps1`（临时工具，没进仓库）。

### 8.22.3 代码怎么接的

- `AsrProbe` 里新增 `Punct` 类：包住 `SherpaOnnxCreateOfflinePunctuation` /
  `SherpaOfflinePunctuationAddPunct`，只做"给一整句加标点"，不决定断句
  （离线标点必须拿到完整句子才能判，边界仍由能量停顿决定）。
- `AssWriter` 新增 `SetPunctFn()`：`Commit()` 时先把草稿过一遍标点模型，
  再接 `WithPunct()` 兜底（模型没给句尾标点的短句，才按老规矩补「。」「，」）。
- `UpgradePunct()`（短停顿的逗号升级句号）现在**只对没有过模型的句子生效**：
  模型给的逗号/问号是它按语义判的，不再二次猜。
- 字数 < 4 的句子不送模型（"好的""这"），省一次推理。
- 主程序 `MpvPlayerWindow::toggleLiveSubtitle()` 找 `models/punct/.../model.int8.onnx`，
  找到就加 `--punct <路径>` 传给助手，找不到就只在日志提示"字幕只补句号"。
- 助手新增三个调试参数：
  - `--punct <model.onnx>`：启用标点模型；
  - `--punct-text "句子|句子"`：只测标点，跑完即退；
  - `--punct-file <utf8 路径>`：同上，一行一句。带中文的句子必须走文件——
    控制台会把命令行参数按 ANSI 转码，助手收到的就是乱码（实测报
    `Invalid byte at position: 0`）。

### 8.22.4 实测

模型加载（int8，Release）：`标点模型: ...（加载 451 ms）`。

六句直测（`--punct-file`，每句耗时同一行）：

```
今天天气不错我们来看一段动画视频      → 今天天气不错，我们来看一段动画视频。   7 ms
请确认字幕能够正常显示在屏幕上        → 请确认字幕能够正常，显示在屏幕上。   6 ms
中间停了两秒半这里应该断成新的一句    → 中间停了两秒半，这里应该断成新的一句。 6 ms
这个模型到底是好还是不好我们测试一下  → 这个模型到底是好还是不好，我们测试一下。 8 ms
好的                                  → 好的（不送模型，原样返回）
我们刚刚说到哪里了呢我想想啊好像是讲那个动画的事
                                      → 我们刚刚说到哪里了呢？我想想啊，好像是讲那个动画的事。 9 ms
共 5 句 / 平均 7 ms
```

实时链路（环回抓取 + 识别 + 标点 + 写 ASS，跑 22 秒）：

```
[断句 1] 音频 4.32s（模型端点）[标点 7ms] 两秒饭，这里应该算成喜剧。
[断句 2] 音频 10.71s（模型端点）[标点 7ms] 查理机。
```

ASS 落盘最后一行：`Dialogue: 0,...,LiveSub,..,,查理机。`——标点确实进到字幕文件里。

单句 6~9 ms，相对识别本身（每块 45~95 ms）可以忽略，不影响实时。

### 8.22.5 边界

- 标点不改善识别准确率：「停了两秒半」仍被识别成「两秒饭」，标点只是把
  已经识别出来的字排得能读。要更准得换更大的 ASR 模型。
- int8 会偶发在语义边界处多插/少插逗号（例："请确认字幕能够正常，显示在屏幕上"
  的逗号位置偏早），换来的是 72 MB / 7 ms；fp32 版体积 3.7 倍、推理更慢，
  质量略好，需要时把 `models/punct/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12/model.onnx`
  放上去即可，代码优先用 int8。
- 模型目录缺失时助手启动日志会打「没找到标点模型」，字幕退回 §8.20 的行为，
  不影响使用。
- 打包时记得把 `models/punct/` 一起带上（`package.ps1` 里已按 ASR 模型的方式补，
  但还没跑过一次完整打包）。
---

## 8.23 首次绿色版打包（1.0.0）

### 8.23.1 打包前先清数据

打包的源是构建目录，本来不带用户数据；但为了确保发出去的包"零历史零登录"，这次
先把手上一份运行数据全清了：

- `%APPDATA%\MediaHub`（浏览历史、断点续播）
- `%LOCALAPPDATA%\MediaHub`（WebView2 profile：Cookie、登录态、缓存，这次 225.6 MB）
- `HKCU\Software\MediaHub`（设置、快捷键）
- `%TEMP%\mediahub*`（运行日志、字幕临时文件，这次 5 个）

清完复查四项都不存在；包内也复查过没有 history / Cookies / WebView2 / *.log / settings。

### 8.23.2 package.ps1 这次补了什么

- 新增标点模型部署：`models\punct\...-int8\` → 包内 `Models\punct\...-int8\model.int8.onnx`（72 MB）。
- 必备文件校验加上 `Models\punct\...\model.int8.onnx`，缺了直接 `exit 1`。
- 「使用说明.txt」补一行标点模型的用途。

### 8.23.3 结果

```
源目录：out\build\x64-release\MediaHub\Release
顶层 exe/dll：14 个
ASR 模型：159.6 MB
标点模型：72 MB
必备文件校验通过
目录：dist\MediaHub-1.0.0-win64   文件 83 个 / 486.2 MB
zip：dist\MediaHub-1.0.0-win64.zip（327.7 MB）
```

### 8.23.4 冷启动实测（解压到空目录再跑）

- 解压到 `%TEMP%\pkgtest\MediaHub-1.0.0-win64`，83 个文件 / 486.2 MB，与源一致。
- `libmpv` 从包内加载：`已加载 libmpv：.../MediaHub-1.0.0-win64/libmpv-2.dll（client API 2.5）`。
- WebView2 正常：`WebView2 浏览器初始化成功` → `网页加载完成`，截图里首页/侧栏/使用说明都正常。
- 实时字幕整条链路在包里跑通（模型路径大小写 `Models\asr` 对 `models/asr` 不敏感）：
  `标点模型: .../models/punct/.../model.int8.onnx（加载 273 ms）`
  `[断句 1] 音频 4.11s（静音停顿）[标点 9ms] 天气不错，我们来看一段动画视频。`
  `[断句 2] 音频 7.81s（静音停顿）[标点 3ms] 请确认字幕能够正常显示在。`
- 退出码 0，无崩溃。

### 8.23.5 还没做的

- 没做安装包（本机没有 Inno Setup / NSIS），发出去的是解压即用的绿色版 zip，
  第一次跑如果提示缺 `VCRUNTIME140.dll`，装包内 `_运行库\vc_redist.x64.exe`。
- 版本号还是 1.0.0，需要改版本时用 `.\package.ps1 -Version 1.0.1`。
---

## 8.24 做成 exe 安装包（Inno Setup）

### 8.24.1 为什么这么做

上一版只出绿色版 zip，用户要「双击就装」的 exe。本机原本没有 Inno Setup / NSIS / 7-Zip，
`winget` 也不存在（`where.exe winget` 退出码 1）。最后的办法是取 Inno Setup 的官方编译器，
不入系统、不写 Program Files：

- NuGet 包 `Tools.InnoSetup 7.1.1`（nuget.org，20.3 MB / 28 秒）里带完整的 ISCC 与语言包，
  解压后把 `tools` 整目录拷到 `%LOCALAPPDATA%\MediaHubBuildTools\InnoSetup`（49.8 MB）。
- 这是便携式编译器，不安装、不注册，删目录即卸载。
- 注意：Inno Setup 7 编译时会打印 `Non-commercial use only`，个人分发没问题；
  商业分发要买它的授权。

### 8.24.2 新增的两个文件

- `installer\MediaHub.iss`：安装脚本。关键设定 —
  AppId 固定 GUID（升级能覆盖安装）、`Compression=lzma2/max` + `SolidCompression=yes`
  （486 MB 压到 307 MB）、`ArchitecturesAllowed=x64compatible`、
  `PrivilegesRequired=admin` + `PrivilegesRequiredOverridesAllowed=dialog`（可以选装到当前用户）、
  `MinVersion=10.0`、中文 + 英文双语向导（用编译器自带 `ChineseSimplified.isl`）、
  图标取 `assets\icon\mediahub.ico`。
  源目录用 `#define SrcDir "..\dist\MediaHub-" + MyAppVersion + "-win64"` 由版本号派生，
  版本可用 `ISCC /DMyAppVersion=1.0.1` 覆盖，不用改脚本。
  任务里两个可选勾选：桌面快捷方式（默认不勾）、安装 VC++ 运行库（默认勾，跑包内
  `_运行库\vc_redist.x64.exe /install /quiet /norestart`）。
  安装完可直接启动（postinstall，静默模式跳过）。
  卸载时弹一次询问：要不要连用户数据（`%APPDATA%\MediaHub`、`%LOCALAPPDATA%\MediaHub`、
  `HKCU\Software\MediaHub`）一起删；选「否」就保留，重装后设置还在。
- `package.ps1` 新增 `-Installer` 和 `-InnoCompiler`。`-Installer` 会在打完 zip 后按顺序找
  ISCC：`-InnoCompiler` 指定 → `%LOCALAPPDATA%\MediaHubBuildTools\InnoSetup\ISCC.exe` →
  `C:\Program Files (x86)\Inno Setup 6\ISCC.exe` 等 → PATH。找不到就抛错说明装什么。

### 8.24.3 结果

```
exe：D:\vs project\MediaHub\dist\MediaHub-1.0.0-setup.exe（307.1 MB）
编译耗时：67.0 秒
```

ISCC 日志确认压缩了 83 个文件（含 `Models\punct\...\model.int8.onnx`、
`Models\asr\...`、`_运行库\vc_redist.x64.exe`），版本资源写入 Setup.exe 校验通过。

### 8.24.4 安装 / 运行 / 卸载实测

- 静默安装（`/VERYSILENT /CURRENTUSER /DIR=%TEMP%\insttest /NOICONS /MERGETASKS="!vcredist,!desktopicon"`）：
  退出码 0，解出 85 个文件 / 490.5 MB（83 个 + `unins000.dat` / `unins000.exe`），
  关键文件全部到位：`MediaHub.exe`、`libmpv-2.dll`、`asr\MediaHubAsr.exe`、
  `Models\punct\...\model.int8.onnx`、`_运行库\vc_redist.x64.exe`、`使用说明.txt`。
- 启动实测：`WebView2 浏览器初始化成功` → `网页加载完成`，`MEDIAHUB_UI_SHOT` 抓到 1600x900
  截图（88 KB），首页、侧栏、下方面板「使用说明 + 画面增强 / 高画质 / 设置」都正常显示，
  地址栏 `https://cn.bing.com/`，无任何历史与登录态。
- 卸载（`unins000.exe /VERYSILENT /SUPPRESSMSGBOXES`）：退出码 0，安装目录整个删掉（残留 0 个文件），
  `HKCU\...\Uninstall\MediaHub_is1` 卸载项消失，用户数据一并清空。
- 改脚本后又重编一次（`/DMyAppVersion=1.0.0`），再走一遍安装 → 85 个文件 / 490.5 MB → 卸载干净，
  确认版本号覆盖与 SrcDir 派生没写坏。

### 8.24.5 以后要发新版

```
.\package.ps1 -Version 1.0.1 -Installer
```

一条命令出两个东西：`dist\MediaHub-1.0.1-win64.zip`（绿色版）和
`dist\MediaHub-1.0.1-setup.exe`（安装版）。只想出安装包就加 `-NoZip`。
装好的用户直接跑新的 setup.exe 会覆盖安装，设置和数据保留。

### 8.24.6 已知限制

- setup.exe 没做数字签名。Windows SmartScreen 会显示「未知发布者」，
  用户要点「更多信息 → 仍要运行」。要彻底去掉得买代码签名证书（EV/OV，一年几百到几千）。
- 安装包体积 307 MB，主要是三个 onnx 模型（RealESRGAN 64 MB + ASR 159 MB + 标点 72 MB）。
  想瘦身可以把标点模型做成可选项，或者首次运行时下载。
- Inno Setup 7 编译器是「非商业使用」授权；将来真要卖软件，需要换授权或用别的封装方案。