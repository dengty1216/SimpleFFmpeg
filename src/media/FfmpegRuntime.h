#pragma once

#include <string>
#include <vector>

namespace player::media {

// 单个 FFmpeg 运行库的版本信息
struct LibraryInfo {
    std::string name;         // 例如 "libavcodec"
    unsigned    version = 0;  // 打包版本号：major << 16 | minor << 8 | micro
    std::string versionText;  // 例如 "63.24.100"
};

// FFmpeg 运行环境查询模块。
// 设计约束：本模块不依赖 Qt，只暴露标准库类型，便于将来在 Linux 下单独编译（TSan 验证）。
class FfmpegRuntime {
public:
    FfmpegRuntime() = delete;

    // 本项目实际链接的 5 个库及其版本
    static std::vector<LibraryInfo> libraries();

    // avcodec_configuration() 的完整编译配置
    static std::string configuration();
};

}  // namespace player::media
