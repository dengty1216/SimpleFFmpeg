#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <QApplication>

#ifdef _WIN32
#include <windows.h>
#endif

#include "app/ProbeRunner.h"
#include "media/FfmpegRuntime.h"
#include "ui/MainWindow.h"

namespace {

void printUsage()
{
    std::printf("SimpleFFmpeg (S1)\n");
    std::printf("  player --selftest\n");
    std::printf("      打印 FFmpeg 运行库版本与编译配置\n");
    std::printf("  player --probe <file> [--frames N] [--out DIR]\n");
    std::printf("      解码视频并导出 PNG，打印统计信息\n");
    std::printf("      --frames N   最多解码 N 帧，0 表示全部（默认 0）\n");
    std::printf("      --out DIR    PNG 输出目录（默认 probe_out）\n");
}

int runSelfTest()
{
    std::printf("[selftest] ffmpeg libraries\n");
    for (const auto& library : player::media::FfmpegRuntime::libraries()) {
        std::printf("  %-14s %s\n", library.name.c_str(), library.versionText.c_str());
    }
    std::printf("\n[selftest] avcodec_configuration()\n%s\n",
                player::media::FfmpegRuntime::configuration().c_str());
    std::printf("\n[selftest] OK\n");
    return 0;
}

}  // namespace

int main(int argc, char* argv[])
{
#ifdef _WIN32
    // 源码与字面量都是 UTF-8（/utf-8），控制台默认是 936(GBK)，不切就会乱码
    SetConsoleOutputCP(CP_UTF8);
#endif

    player::app::ProbeOptions probeOptions;
    bool hasProbeCommand = false;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];

        if (std::strcmp(arg, "--selftest") == 0) {
            return runSelfTest();
        }
        if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0) {
            printUsage();
            return 0;
        }
        if (std::strcmp(arg, "--probe") == 0 && i + 1 < argc) {
            probeOptions.inputPath = argv[++i];
            hasProbeCommand = true;
            continue;
        }
        if (std::strcmp(arg, "--frames") == 0 && i + 1 < argc) {
            probeOptions.frameLimit = std::atoi(argv[++i]);
            continue;
        }
        if (std::strcmp(arg, "--out") == 0 && i + 1 < argc) {
            probeOptions.outputDir = argv[++i];
            continue;
        }
    }

    // 命令行模式不需要 QApplication，直接跑完退出
    if (hasProbeCommand) {
        return player::app::runProbe(probeOptions);
    }

    QApplication app(argc, argv);
    player::ui::MainWindow window;
    window.show();
    return app.exec();
}
