#pragma once

#include <string>

namespace player::app {

// 纯解码阶段的无界面验证：打开文件 → 打印流信息 → 解码 → 导出 PNG → 打印统计
struct ProbeOptions {
    std::string inputPath;
    std::string outputDir = "probe_out";
    int         frameLimit = 0;      // 0 表示不限
    int         saveFrameCount = 10; // 只保存前 N 帧，避免刷出一堆文件
};

// 返回 0 成功，非 0 失败
int runProbe(const ProbeOptions& options);

}  // namespace player::app
