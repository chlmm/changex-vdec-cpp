#ifndef VDEC_CORE_H
#define VDEC_CORE_H

#include <functional>
#include <memory>
#include <cstdint>
#include "FrameData.h"

using FrameCallback = std::function<void(FrameData)>;
using ErrorCallback = std::function<void(const char*)>;
using PerformanceCallback = std::function<void(double, uint32_t, uint32_t)>;

struct VdecConfig {
    uint32_t deviceId = 0;
    uint32_t channelId = 0;
    uint32_t inWidth = 1920;
    uint32_t inHeight = 1080;
    uint32_t outWidth = 0;
    uint32_t outHeight = 0;
    uint32_t pixelFormat = 0;  // 0: YUV420SP, 1: RGB888
    const char* inputFilePath = nullptr;
    uint32_t interval = 0;
    uint32_t sendTimes = 1;
    uint32_t inFormat = 0;     // 0: H264, 1: H265
    uint32_t inBitwidth = 8;   // 8 or 10
    uint32_t outWidthStride = 4096;
    uint32_t outHeightStride = 4096;
    uint32_t refFrameNum = 8;
    uint32_t displayFrameNum = 2;
    uint32_t allocNum = 20;
};

class VdecCore {
public:
    VdecCore();
    ~VdecCore();

    void setConfig(const VdecConfig& config);
    void setFrameCallback(FrameCallback cb);
    void setErrorCallback(ErrorCallback cb);
    void setPerformanceCallback(PerformanceCallback cb);

    bool initialize();
    bool startDecode();
    void stopDecode();
    void cleanup();

    bool isRunning() const;
    uint32_t getSuccessCount() const;
    uint32_t getFailCount() const;

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

#endif // VDEC_CORE_H
