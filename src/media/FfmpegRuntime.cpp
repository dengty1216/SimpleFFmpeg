#include "media/FfmpegRuntime.h"

#include "media/detail/FfmpegCommon.h"

#include <cstdio>

namespace player::media {
namespace {

// 把 major<<16 | minor<<8 | micro 的打包版本号转成 "63.24.100"
std::string toVersionText(unsigned version)
{
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%u.%u.%u",
                  version >> 16, (version >> 8) & 0xFFu, version & 0xFFu);
    return buffer;
}

}  // namespace

std::vector<LibraryInfo> FfmpegRuntime::libraries()
{
    const struct {
        const char* name;
        unsigned    version;
    } kLibraries[] = {
        {"libavutil",     avutil_version()},
        {"libavcodec",    avcodec_version()},
        {"libavformat",   avformat_version()},
        {"libswscale",    swscale_version()},
        {"libswresample", swresample_version()},
    };

    std::vector<LibraryInfo> result;
    result.reserve(sizeof(kLibraries) / sizeof(kLibraries[0]));
    for (const auto& library : kLibraries) {
        result.push_back({library.name, library.version, toVersionText(library.version)});
    }
    return result;
}

std::string FfmpegRuntime::configuration()
{
    const char* text = avcodec_configuration();
    return text != nullptr ? text : "";
}

}  // namespace player::media
