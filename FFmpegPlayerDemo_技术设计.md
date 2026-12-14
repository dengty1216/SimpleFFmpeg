# FFmpeg 播放器 Demo —— 技术栈与框架设计（D 盘工作版）

> 文档目的：在写业务代码之前，把「用什么技术、怎么分层、需要装什么」定下来，供审核现有环境能否支撑。
> **路径基准**：本文所有路径均以 `D:\Code\SimpleFFmpeg` 为根（D 盘为 SSD，代码、SDK、构建产物全部放这里）。
> 唯一例外：Qt 仍安装在 `E:\Qt\6.8.3\msvc2022_64`，不迁移。
> 状态：**待审核**（环境验证已通过，代码未开始）

---

## 一、结论：环境能否支撑

**能支撑。FFmpeg SDK 已就位并完成实测验证（编译、链接、运行三步全通），没有阻断项。**

| 能力 | 结论 | 依据 |
|---|---|---|
| Qt 桌面开发 | 满足 | `E:\Qt\6.8.3\msvc2022_64`，含 Widgets / Multimedia / OpenGLWidgets |
| 编译工具链 | 满足 | VS2026 Community，MSVC 14.44 / 14.51 / 14.52 三套 |
| 构建系统 | 满足 | CMake 4.3.1-msvc1（VS 自带） |
| **FFmpeg SDK** | **满足（已实测）** | `D:\Code\SimpleFFmpeg\ffmpeg-9.1-full_build-shared`，x64，`.lib` 齐全，MSVC 链接成功 |
| 测试素材 | 满足 | `D:\Code\SimpleFFmpeg\assets\test_1080p_h264.mp4`（1080p / H.264 High / AAC） |
| 音频输出 | 满足 | Qt Multimedia 已装，用 `QAudioSink`，**不需要 SDL2** |
| 数据竞争检测（TSAN） | **缺** | WSL 未安装发行版、clang 未安装；Windows/MSVC 本身不支持 TSan |
| 磁盘 | 满足 | D 盘 SSD 承载代码与构建；E 盘仍有 Qt |

---

## 二、审核要点（请重点看这五条）

1. **是否接受 FFmpeg 9.1**（已下载并验证），而不是换成 7.1。9.1 的代价是部分老教程 API 已删除，收益是 soname 与 Qt 自带版本不同、不会互相覆盖。
2. **是否接受「调试期不拷贝 DLL」**。五个 DLL 合计约 **129 MiB**，每次构建都复制会明显拖慢；改为调试时用 PATH 指向 `ffmpeg-9.1-full_build-shared\bin`，只在打包时集中复制。
3. **是否为「数据竞争验证」安装 WSL2 + clang**。这是唯一需要改动系统环境的动作，也是唯一能拿到真实 TSan 报告的路径。
4. **音频后端用 `QAudioSink` 还是 SDL2**。建议 `QAudioSink`：少一个依赖、复用 Qt 能力、职责边界清晰。
5. **渲染先 `QWidget + QPainter`，4K 再上 OpenGL**。与你 StockPractice 的结论一致。

---

## 三、技术栈清单

### 3.1 核心依赖（版本已锁定）

| 类别 | 组件 | 版本 / 形态 | 位置 | 用途 |
|---|---|---|---|---|
| 语言 | C++ | C++17 | — | 整体实现 |
| UI | Qt Widgets | 6.8.3 msvc2022_64 | `E:\Qt\6.8.3` | 窗口、控件、绘制 |
| 音频输出 | Qt Multimedia（`QAudioSink`） | 6.8.3 | 同上 | PCM 推送声卡 |
| 解码 | libavformat / libavcodec / libavutil / libswscale / libswresample | **9.1**（`avcodec 63.24.100`、`avutil 61.19.100`、`avformat 63.16.100`、`swscale 10.5.100`、`swresample 7.6.100`） | `D:\Code\SimpleFFmpeg\ffmpeg-9.1-full_build-shared` | 解封装、软解 H.264、像素转换、重采样 |
| 构建 | CMake | 4.3.1-msvc1 | VS 自带 | 工程配置 |
| 编译器 | MSVC | 14.52（备选 14.44） | VS2026 | 编译链接 |
| 调试 | WinDbg / VS 调试器 | — | 已有 | 崩溃与内存问题 |
| 竞态检测 | clang + ThreadSanitizer | clang 18+ | WSL2 Ubuntu | 复现并验证数据竞争 |

### 3.2 明确不引入的东西（以及原因）

| 不引入 | 原因 |
|---|---|
| QMediaPlayer / QtMultimedia 的播放器封装 | 它内部已用 FFmpeg 解好码，再用它等于没做，面试一问就穿 |
| SDL2 / DirectShow | 音频和窗口 Qt 都能做，多一个依赖只增加部署成本 |
| QML / QML Video | 性能敏感部分不用 QML Canvas；本 Demo 重点在解码链路而非 UI 表现力 |
| FFmpeg 源码编译 | 预编译包已验证可用，再编译只是把时间耗在 MSYS2 上 |
| 硬解（D3D11VA / DXVA2 / MediaCodec） | 属于 L3 能力，本 Demo 不做，避免简历说不清楚 |
| avdevice / avfilter | 我们用不到设备采集和滤镜，且 `avfilter-12.dll` 单文件 103 MB |

### 3.3 版本选择：9.1 与 7.1 的取舍

已下载的是 **9.1**，与最初设想的 7.1 有两处实质差异，必须记录清楚：

**收益**

- soname 是 `avcodec-63` / `avutil-61` / `avformat-63` / `swscale-10` / `swresample-7`，而 Qt 6.8.3 自带的是 `avcodec-61` 那一套（7.x）。**文件名不同 → 不会出现同名 DLL 互相覆盖的问题**，原方案的这一条风险直接消失。
- 编解码器更全，后续想试 H.265 / AV1 不用再换包。

**代价：网上教程里部分 API 已被删除**

| 已删除 / 已废弃的 API | 9.1 里应该用什么 | 备注 |
|---|---|---|
| `avcodec_close()` | `avcodec_free_context(&ctx)` | 9.1 头文件中已完全不存在 |
| `av_register_all()` / `avcodec_register_all()` | 不需要任何注册调用 | 5.0 起移除 |
| `avcodec_decode_video2()` / `avcodec_decode_audio4()` | `avcodec_send_packet()` + `avcodec_receive_frame()` | 5.0 起移除 |
| `AVCodecContext::channels` / `channel_layout` | `ch_layout`（`AVChannelLayout`） | 写音频那步一定会碰到 |
| `avpicture_*` | `av_image_*` | 早已移除 |
| `av_init_packet()` | `av_packet_alloc()` + `av_packet_unref()` | 9.1 中已标记废弃，可能不参与编译 |

**已实测存在、方案要用的 API**（逐个在头文件中确认过）：

`avcodec_send_packet` / `avcodec_receive_frame` / `avcodec_parameters_to_context` / `avcodec_alloc_context3` / `avcodec_open2` / `avcodec_free_context` / `av_find_best_stream` / `avformat_seek_file` / `sws_scale` / `swr_alloc_set_opts2`

**遇到教程代码编译不过时的处理原则**：不要猜，直接 `grep` 头文件确认真实签名。这个习惯本身就是面试可讲的能力。

---

## 四、环境现状与验证记录

### 4.1 FFmpeg SDK（已验证可用）

| 验证项 | 方法 | 结果 |
|---|---|---|
| 自带工具可运行 | `ffmpeg.exe -version` | 通过，输出 `ffmpeg version 9.1-full_build-www.gyan.dev` |
| 架构 | 读 PE 头 `Machine` 字段 | 6 个二进制全部 **x64**（0x8664） |
| MSVC 导入库 | 检查 `lib\*.lib` | `avcodec / avformat / avutil / swscale / swresample` 五个 `.lib` 齐全（`.dll.a` 是 MinGW 的，忽略） |
| MSVC 链接 | `cl /EHsc /std:c++17` + 五个 `.lib` | 通过，退出码 0，仅 `C4819` 代码页告警 |
| 运行 | 执行链接产物 | 通过，正确打印五个库版本号与 `avcodec_configuration()` |
| 运行时依赖 | `dumpbin /dependents avcodec-63.dll` | 仅系统 DLL + `avutil-61` + `swresample-7`，**不带 libgcc / libwinpthread**，可独立部署 |
| 编解码能力 | 生成并探测测试片 | 通过，`h264 High / 1920x1080 / yuv420p / 30fps` + `aac LC` |

**必需 DLL 体积**（用于部署评估）：

| 文件 | 大小 |
|---|---|
| avcodec-63.dll | 97.2 MiB |
| avformat-63.dll | 25.5 MiB |
| avutil-61.dll | 3.0 MiB |
| swscale-10.dll | 2.4 MiB |
| swresample-7.dll | 0.5 MiB |
| **合计** | **≈ 128.6 MiB** |

（`avfilter-12.dll` 103 MiB、`avdevice-63.dll` 7 MiB 我们用不到，不部署。）

### 4.2 与 Qt 自带 FFmpeg 的关系

Qt 6.8.3 的 Multimedia 后端就是 FFmpeg，`E:\Qt\6.8.3\msvc2022_64\bin` 下有 `avcodec-61.dll` / `avformat-61.dll` / `avutil-59.dll` / `swscale-8.dll` / `swresample-5.dll`，以及 `Qt6FFmpegMediaPluginImplPrivate`。

结论与处理：

- 这是 Qt 的**私有构建**，没有头文件和导入库，**不能拿来开发**。
- 我们是 9.1（`avcodec-63`），与 Qt 的 7.x（`avcodec-61`）**文件名不同，不会互相覆盖**，可以共存。
- 我们只用 `QAudioSink` 输出声音，不走 Qt 的 FFmpeg 媒体插件，正常情况下进程里不会加载 Qt 那套库。
- **绝对不要**用 `QMediaPlayer` 做播放，那样解码就没我们什么事了。

### 4.3 数据竞争验证（TSAN）的现实约束

- **MSVC 没有 ThreadSanitizer**，是编译器能力缺失，不是配置问题。
- **clang 在 Windows 上同样不支持 TSan**（官方支持平台是 Linux / macOS / FreeBSD / NetBSD）。
- 本机现状：WSL 无发行版、无 clang、无 docker。

| 方案 | 需要做什么 | 能拿到什么 | 建议 |
|---|---|---|---|
| A. WSL2 + Ubuntu + clang | `wsl --install`，`apt install clang cmake` | 真实的 `ThreadSanitizer: data race` 报告，可截图、可复跑 | **推荐** |
| B. Linux 虚拟机 / 云主机 | 装 VM 或租机器 | 同 A | 备选 |
| C. 不装，纯代码审查 + 断言 + 压力循环 | 无 | 只能靠讲，拿不出报告 | 不推荐 |

**这个选择会反向约束架构**：为了让同一份队列代码能在 Linux 跑 TSan，核心层（队列、时钟、帧缓冲）必须是**纯 C++、零 Qt 依赖**。这一条已写进第五节的分层设计。

### 4.4 测试素材

`D:\Code\SimpleFFmpeg\assets\test_1080p_h264.mp4`

| 属性 | 值 |
|---|---|
| 时长 / 大小 | 5 s / 3.58 MB |
| 视频 | H.264 High，1920×1080，yuv420p，30 fps |
| 音频 | AAC LC，48 kHz |

由 SDK 自带 `ffmpeg.exe` 生成，后续 S1 解码验证、S2 播放验证都用它。真实片源可以之后再补一个长一点的。

---

## 五、框架结构

### 5.1 分层

```
┌──────────────────────────────────────────────────────────┐
│ 表现层（Qt Widgets，仅主线程）                              │
│   MainWindow        VideoWidget        ControlBar         │
│   打开文件/进度条     paintEvent 画 QImage  播放/暂停/停止     │
└───────────────────────────┬──────────────────────────────┘
                            │ 状态 / 信号槽（Qt::QueuedConnection）
┌───────────────────────────┴──────────────────────────────┐
│ 控制层（PlayerController，状态机 + 线程生命周期）            │
│   Idle → Opening → Playing ⇄ Paused → Stopping → Idle     │
│   职责：起停线程、派发 seek、统一错误出口                     │
└───────────────────────────┬──────────────────────────────┘
                            │ 纯 C++ 接口（不依赖 Qt）
┌───────────────────────────┴──────────────────────────────┐
│ 媒体核心层（纯 C++，可在 Linux 下单独编译，给 TSAN 用）        │
│   PacketQueue  FrameQueue  MediaClock  MediaTypes         │
└───────────────────────────┬──────────────────────────────┘
                            │
┌───────────────────────────┴──────────────────────────────┐
│ 解封装 / 解码层（依赖 FFmpeg）                              │
│   Demuxer   VideoDecoder   AudioDecoder                   │
│   avformat   avcodec       avcodec + swr                  │
└───────────────────────────┬──────────────────────────────┘
                            │
┌───────────────────────────┴──────────────────────────────┐
│ 平台适配层（依赖 Qt）                                       │
│   QtAudioSink（swr → QAudioSink）  QtFrameConverter（sws → QImage）│
└──────────────────────────────────────────────────────────┘
```

关键原则：**依赖只能向下，核心层不知道 Qt 存在**。这一条同时解决三件事——可测试、可上 TSan、面试时讲得清分层。

### 5.2 线程模型

| 线程 | 职责 | 独有资源 | 与其他线程的交互 | 天然竞争点 |
|---|---|---|---|---|
| 主线程（Qt） | 事件循环、绘制、控件响应 | `QWidget`、`QPainter` | 收 queued 信号；向控制层发命令 | 关窗时与解码线程抢着释放对象 |
| Demux 线程 | `av_read_frame` 循环，按流分发 | `AVFormatContext` | 向两个 PacketQueue push；响应 seek | seek 时正在 push 的包 vs 队列清空 |
| Video 解码线程 | `avcodec_receive_frame` + `sws_scale` | `AVCodecContext`、`SwsContext` | pop 视频包队列，push FrameQueue | `avcodec_flush_buffers` 只能在本线程调用 |
| Audio 线程 | 解码 + `swr_convert` + 写入 sink | `AVCodecContext`、`SwrContext`、`QAudioSink` | 写共享时钟 | 时钟读写在两个线程 |
| 音频回调（Qt 内部） | 拉取 PCM | — | 推进 MediaClock | 与视频线程读时钟竞争 |

线程总数控制在 3 个自建线程 + Qt 自己那一个。**线程越多，讲不清楚的地方越多**。

### 5.3 数据流

```
UI: 点播放
  └─ PlayerController::play()          置 state=Playing，notify_all
       └─ Demux 线程   av_read_frame → 按 stream_index 入队（队列满则阻塞）
            ├─ VideoDecoder 线程  send_packet / receive_frame（循环到 EAGAIN）
            │     └─ sws_scale → AV_PIX_FMT_RGBA → FrameQueue（双缓冲，满则丢旧帧）
            │           └─ emit frameReady（QueuedConnection，带 context 对象）
            │                 └─ UI: update() → paintEvent → drawImage
            └─ AudioDecoder 线程  → swr_convert → QAudioSink::write
                  └─ 已写字节数 / 每秒字节数 → MediaClock（atomic，微秒）
                       └─ 视频线程按主时钟调度：pts > clock 就等，落后 > 80 ms 就丢帧
```

### 5.4 目录结构（D 盘实际布局）

```
D:\Code\SimpleFFmpeg\
├─ CMakeLists.txt
├─ assets\
│  └─ test_1080p_h264.mp4                 # 已生成，5s / 1080p / H.264 + AAC
├─ ffmpeg-9.1-full_build-shared\          # SDK 原地保留，不移动、不复制
│  ├─ bin\                                 # ffmpeg.exe + 7 个 dll
│  ├─ include\                             # libavcodec / libavformat / ...
│  └─ lib\                                 # *.lib（MSVC）+ *.dll.a（MinGW，忽略）
├─ build\                                 # CMake 构建目录，不入版本库
├─ src\
│  ├─ main.cpp
│  ├─ ui\
│  │  ├─ MainWindow.{h,cpp}               # 打开/进度/状态栏/错误提示
│  │  ├─ VideoWidget.{h,cpp}              # paintEvent 绘制 QImage + 等比缩放
│  │  └─ ControlBar.{h,cpp}               # 播放/暂停/停止/进度拖拽
│  ├─ player\
│  │  └─ PlayerController.{h,cpp}         # 状态机、线程起停、seek 派发
│  ├─ core\                                # 纯 C++，零 Qt 依赖
│  │  ├─ MediaTypes.h                     # Packet/Frame/时间基定义
│  │  ├─ PacketQueue.{h,cpp}              # 有界阻塞队列
│  │  ├─ FrameQueue.{h,cpp}               # 帧缓冲
│  │  └─ MediaClock.{h,cpp}               # 音频主时钟
│  ├─ media\                               # FFmpeg 封装
│  │  ├─ Demuxer.{h,cpp}
│  │  ├─ VideoDecoder.{h,cpp}
│  │  └─ AudioDecoder.{h,cpp}
│  └─ platform\                            # Qt 适配
│     ├─ QtAudioSink.{h,cpp}
│     └─ QtFrameConverter.{h,cpp}
└─ tools\race_probe\                       # 无 UI 核心层测试，Linux + TSan 专用
   ├─ CMakeLists.txt
   └─ main.cpp
```

**路径注意事项**

- SDK 目录**保持原样**，不要在工程里再拷一份 include/lib；CMake 用变量指向它。
- 构建目录固定为 `D:\Code\SimpleFFmpeg\build`，别放到 C 盘临时目录，避免 SSD 优势白白丢掉。
- 源码、资源、构建产物全部在 D 盘；只有 Qt 在 E 盘，通过 `CMAKE_PREFIX_PATH` 引用。
- CMake 里路径统一用正斜杠 `/`，避免反斜杠转义问题。

---

## 六、关键技术点（会写进简历 / 会被追问的部分）

### 6.1 FFmpeg 调用链（已按 9.1 校正）

| 阶段 | 调用 | 必须讲清楚的坑 |
|---|---|---|
| 初始化 | `avformat_open_input` → `avformat_find_stream_info` → `av_find_best_stream` ×2 | 不调 `find_stream_info` 拿不到可靠的分辨率/帧率 |
| 解码器 | `avcodec_alloc_context3` → `avcodec_parameters_to_context` → `avcodec_open2` | 顺序反了会丢 extradata（SPS/PPS） |
| 读包 | `av_read_frame` → 按 `pkt->stream_index` 分流 | 读出的包必须 `av_packet_unref`，否则泄漏 |
| 解码 | `avcodec_send_packet` + `while(avcodec_receive_frame()==0)` | 一次 send 可能出多帧（B 帧重排序），必须循环到 `EAGAIN`；send 返回 `EAGAIN` 说明要先取空输出 |
| 转格式 | `sws_scale` 到 `AV_PIX_FMT_RGBA` | dstStride 用 `QImage::bytesPerLine()`，不能用 `width*4`，对齐差 4 字节就是花屏 |
| seek | `avformat_seek_file(..., AVSEEK_FLAG_BACKWARD)` → 清队列 → 解码线程内 `avcodec_flush_buffers` | BACKWARD 定位到**之前的关键帧**，首帧 PTS 一定小于目标；`flush` 不能跨线程调 |
| 释放 | `sws_freeContext` / `swr_free` / `avcodec_free_context` / `avformat_close_input` | **9.1 没有 `avcodec_close`**；顺序错就是崩溃，且必须在 join 之后 |

### 6.2 本项目里的 lambda（真实工作场景，不是硬凑）

| 出现位置 | 写法 | 面试价值 |
|---|---|---|
| 队列阻塞等待 | `cv.wait(lock, [this]{ return !m_q.empty() \|\| m_abort; })` | 讲伪唤醒、丢唤醒，为什么必须用谓词版 |
| 跨线程投递 | `QMetaObject::invokeMethod(this, [this,img]{...}, Qt::QueuedConnection)` | functor 版 vs 字符串版、为什么必须给接收者 |
| 信号槽 | `connect(dec, &VideoDecoder::frameReady, this, [this](const QImage&){...}, Qt::QueuedConnection)` | 第 4 参 context 让连接随对象销毁自动断开——正是 StockPractice 里 `disconnect` 挡不住 reply 重入的正解 |
| 统一错误出口 | `auto fail = [this](const QString& m){ ... };` | 讲 `[&]` 跨线程捕获局部变量的悬垂 |

### 6.3 已知风险与对策

| 风险 | 后果 | 对策 |
|---|---|---|
| 调试时找不到 `avcodec-63.dll` | 启动即失败 | PATH 加 `bin`，或用第 7.2 的 VS 调试环境变量 |
| 构建时复制 129 MiB DLL | 每次构建都慢 | 去掉 `POST_BUILD` 拷贝，改为打包时一次性复制 |
| FFmpeg 头文件 UTF-8 告警 | `C4819` 刷屏 | 统一加 `/utf-8` |
| 误用 9.1 已删除的 API | 编译报"未定义标识符" | 查第 3.3 对照表，或直接 grep 头文件 |
| `QImage` 跨线程共享同一 buffer | 画面错乱、撕裂 | 发送前 `detach()`，或每帧独立 buffer |
| MSVC 14.52 编译，Qt 官方二进制是 14.4x 构建 | 极小概率链接/CRT 报错 | 已装 14.44，可切工具集回退 |
| seek 只 flush 视频不 flush 音频 | 音画错位 | 两条解码链路都 flush，队列都清 |
| 4K 软解性能不足 | 掉帧、CPU 跑满 | 只保证 1080p 30fps，4K 不做承诺 |
| 关窗时序错误 | 崩溃 | 置 abort → notify_all → join → 才释放 |

---

## 七、构建配置（已按 D 盘与 129 MiB DLL 修正）

### 7.1 CMakeLists.txt 骨架

```cmake
cmake_minimum_required(VERSION 3.21)
project(SimpleFFmpeg LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

if(MSVC)
    add_compile_options(/utf-8)          # 消除 FFmpeg 头文件的 C4819
endif()

set(FFMPEG_ROOT "${CMAKE_SOURCE_DIR}/ffmpeg-9.1-full_build-shared")

add_library(ffmpeg INTERFACE)
target_include_directories(ffmpeg INTERFACE "${FFMPEG_ROOT}/include")
target_link_libraries(ffmpeg INTERFACE
    "${FFMPEG_ROOT}/lib/avformat.lib"
    "${FFMPEG_ROOT}/lib/avcodec.lib"
    "${FFMPEG_ROOT}/lib/swscale.lib"
    "${FFMPEG_ROOT}/lib/swresample.lib"
    "${FFMPEG_ROOT}/lib/avutil.lib")

find_package(Qt6 REQUIRED COMPONENTS Widgets Multimedia)

add_executable(player WIN32
    src/main.cpp
    src/ui/MainWindow.cpp
    src/ui/VideoWidget.cpp
    src/ui/ControlBar.cpp
    src/player/PlayerController.cpp
    src/core/PacketQueue.cpp
    src/core/FrameQueue.cpp
    src/core/MediaClock.cpp
    src/media/Demuxer.cpp
    src/media/VideoDecoder.cpp
    src/media/AudioDecoder.cpp
    src/platform/QtAudioSink.cpp
    src/platform/QtFrameConverter.cpp
    src/ui/MainWindow.h
    src/ui/VideoWidget.h
    src/ui/ControlBar.h
    src/player/PlayerController.h
    src/core/MediaTypes.h
    src/core/PacketQueue.h
    src/core/FrameQueue.h
    src/core/MediaClock.h
    src/media/Demuxer.h
    src/media/VideoDecoder.h
    src/media/AudioDecoder.h
    src/platform/QtAudioSink.h
    src/platform/QtFrameConverter.h
)

target_link_libraries(player PRIVATE Qt6::Widgets Qt6::Multimedia ffmpeg)

# 只对 Visual Studio 生成器有效：调试期用 PATH 找 DLL，不复制文件
if(MSVC)
    set_target_properties(player PROPERTIES
        VS_DEBUGGER_ENVIRONMENT "PATH=${FFMPEG_ROOT}/bin;$ENV{PATH}")
endif()
```

FFmpeg 头文件必须 `extern "C"` 包裹，否则 MSVC 下 C++ 名称修饰会导致链接找不到符号。

### 7.2 配置与构建命令

```powershell
cmake -S D:\Code\SimpleFFmpeg -B D:\Code\SimpleFFmpeg\build -A x64 `
      -DCMAKE_PREFIX_PATH=E:\Qt\6.8.3\msvc2022_64

cmake --build D:\Code\SimpleFFmpeg\build --config Debug
```

- 生成器默认走 Visual Studio；若名称不匹配，用 `cmake --help` 查看本机实际名称（VS2026 可能是 `Visual Studio 18 2026`）。
- 用 Ninja 生成器时 `VS_DEBUGGER_ENVIRONMENT` 不生效，需要额外的 `run.bat` 设置 PATH。
- 运行 exe 时若报找不到 DLL：把 `ffmpeg-9.1-full_build-shared\bin` 加到 PATH，或临时复制那 5 个 DLL 到 exe 同级。

### 7.3 打包部署（只在需要交付时做）

```powershell
$root = "D:\Code\SimpleFFmpeg"
$out  = "$root\build\package"
New-Item -ItemType Directory -Force -Path $out | Out-Null
Copy-Item "$root\build\Debug\player.exe" $out
"avcodec-63.dll","avformat-63.dll","avutil-61.dll","swscale-10.dll","swresample-7.dll" |
    ForEach-Object { Copy-Item "$root\ffmpeg-9.1-full_build-shared\bin\$_" $out }
& "E:\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe" "$out\player.exe"
```

只复制实际用到的 5 个 FFmpeg DLL，不要整目录拷贝（会把 `avfilter-12.dll` 那 103 MiB 也带上）。

---

## 八、验收标准

1. 打开 `assets\test_1080p_h264.mp4`，画面与声音正常输出
2. 播放 / 暂停 / 停止 / 单帧步进
3. 拖动进度条 seek 后音画都正确，首帧不花屏
4. 状态栏显示：分辨率、帧率、当前 PTS、队列水位、单帧解码耗时
5. 连续拖动 50 次、连续开关窗口 20 次，不崩、不挂、内存不持续增长
6. TSan 跑核心层测试，报告中的竞态已修复（若走 WSL 方案）

---

## 九、里程碑（含当前状态）

| 阶段 | 目标 | 完成标志 | 前置 | 状态 |
|---|---|---|---|---|
| S0.1 | 获取 SDK | `lib\*.lib` 齐全、x64 | — | **已完成** |
| S0.2 | 落位目录 | `D:\Code\SimpleFFmpeg\ffmpeg-9.1-full_build-shared` | S0.1 | **已完成** |
| S0.3 | 最小工程 | CMake 配置/编译成功，打印版本号 | S0.2 | 待做（探针已在临时目录验证通过） |
| S0.4 | Qt 共存 | 同一个 exe 弹出空窗口 | S0.3 | 待做 |
| S1 | 纯解码 | 无 UI，解 100 帧存 PNG，PTS 正确 | S0.4 | 待做 |
| S2 | 单线程播放 | QWidget 连续播放 | S1 | 待做 |
| S3 | 三线程化 | 有界队列 + 播放/暂停 + 队列水位 | S2 | 待做 |
| S4 | 音频与同步 | QAudioSink 出声，音频主时钟，音画不漂 | S3 | 待做 |
| S5 | seek 与清理 | 拖动正确、关窗不崩、内存稳定 | S4 | 待做 |
| S6 | 竞态验证 | TSan 报告 → 修复 → 复跑无报告 | S5 + WSL | 待做（依赖 WSL 决策） |
| S7 | 简历与问答 | 2 条项目描述 + 追问清单 | S6 | 待做 |

S1 与 S2 分开做：先把「解码对不对」和「渲染对不对」解耦，出问题才好定位。

---

## 十、需要你决定的 5 件事

| # | 决策点 | 我的建议 | 备选 |
|---|---|---|---|
| 1 | 保留 FFmpeg 9.1 还是换 7.1 | **保留 9.1**（已验证可用、不与 Qt 撞名） | 重新下载 7.1 |
| 2 | 是否装 WSL2 做 TSan | 装 | 虚拟机 / 放弃 TSan |
| 3 | 音频后端 | `QAudioSink` | SDL2 |
| 4 | 渲染 | `QWidget + QPainter` | `QOpenGLWidget` |
| 5 | 调试期 DLL 策略 | PATH 指向 SDK 的 bin，不复制 | 复制到 exe 同级（每次构建慢） |

---

## 十一、审核清单

- [ ] 认可「不引入 QtMultimedia 播放器封装、核心层零 Qt 依赖、SDK 原地不动」这三条原则
- [ ] 确认保留 FFmpeg 9.1，并接受第 3.3 节的 API 差异
- [ ] 确认调试期不复制 129 MiB DLL，改用 PATH / 调试环境变量
- [ ] 确认是否安装 WSL2 + clang（影响「数据竞争」能否出工具报告）
- [ ] 确认音频后端选 `QAudioSink`
- [ ] 确认渲染先做 QWidget，不上 OpenGL
- [ ] 确认目录布局：代码与 SDK 都在 `D:\Code\SimpleFFmpeg`，Qt 留在 E 盘
- [ ] 确认设计定稿后再出 SVG 架构图

---

## 附录 A：本次环境验证的具体记录

| 项 | 内容 |
|---|---|
| 验证日期 | 2026-12-14 |
| SDK 来源 | `ffmpeg-9.1-full_build-shared.7z`（gyan.dev full build，GPLv3，MSYS2 / gcc 16.2 构建） |
| 库版本 | `libavutil 61.19.100` / `libavcodec 63.24.100` / `libavformat 63.16.100` / `libswscale 10.5.100` / `libswresample 7.6.100` |
| 架构验证 | `ffmpeg.exe`、`avcodec-63.dll`、`avformat-63.dll`、`avutil-61.dll`、`swscale-10.dll`、`swresample-7.dll` 全部 x64 |
| 编译验证 | `cl /nologo /EHsc /std:c++17` + 五个 `.lib`，退出码 0，仅 `C4819` 告警 |
| 运行验证 | 链接产物正确输出五个库版本号与 `avcodec_configuration()`，退出码 0 |
| 依赖验证 | `dumpbin /dependents avcodec-63.dll`：仅系统 DLL + `avutil-61` + `swresample-7` |
| 素材验证 | `ffprobe` 确认 `h264 / High / 1920x1080 / yuv420p / 30fps` + `aac / LC` |
| 未验证项 | 与 Qt 同进程共存（S0.4 验证）、超过 5 秒的长片源、音频设备输出 |
