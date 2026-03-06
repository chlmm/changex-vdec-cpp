# VDEC 模块集成与解耦设计方案

## 一、需求

将 `back/vdec_sample/src/` 的 VDEC 模块集成到主项目 `src/`,与 OpenGL 界面连接,**完全解耦** (VDEC不依赖 Qt)。

---

## 二、架构设计

### 三层架构

```
┌─────────────────────────┐
│   Qt UI (main.cpp)     │  窗口、按钮
└───────────┬─────────────┘
            │
┌───────────▼─────────────┐
│ VdecDecoder (Qt适配)    │  信号槽、回调适配
└───────────┬─────────────┘
            │ 纯C++接口
┌───────────▼─────────────┐
│  VdecCore (纯C++)       │  ACL/CANN API【无Qt依赖】
└─────────────────────────┘
```

### 目录结构

```
src/
├── AscendVdec/              # 纯C++核心 (无Qt依赖)
│   ├── FrameData.h          # 帧数据结构
│   ├── VdecCore.h           # 核心接口
│   └── VdecCore.cpp         # 核心实现 (重构自Vdec.cpp)
├── Widget/                  # Qt界面组件
│   └── YuvGLWidget.h/cpp
├── VdecDecoder.h/cpp        # Qt适配层
└── main.cpp
```

### 数据流

```
VdecCore → FrameData(回调) → VdecDecoder → Qt信号(QueuedConnection) → MainWindow → YuvGLWidget
```

---

## 三、核心接口代码

### 3.1 FrameData.h

```cpp
#ifndef FRAME_DATA_H
#define FRAME_DATA_H
#include <cstdint>

struct FrameData {
    uint8_t* yPlane = nullptr;
    uint8_t* uvPlane = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t pts = 0;
    bool isValid = false;

    ~FrameData() { delete[] yPlane; delete[] uvPlane; }
    FrameData(const FrameData&) = delete;
    FrameData& operator=(const FrameData&) = delete;

    FrameData(FrameData&& other) noexcept
        : yPlane(other.yPlane), uvPlane(other.uvPlane)
        , width(other.width), height(other.height)
        , pts(other.pts), isValid(other.isValid) {
        other.yPlane = nullptr; other.uvPlane = nullptr; other.isValid = false;
    }

    FrameData& operator=(FrameData&& other) noexcept {
        if (this != &other) {
            delete[] yPlane; delete[] uvPlane;
            yPlane = other.yPlane; uvPlane = other.uvPlane;
            width = other.width; height = other.height;
            pts = other.pts; isValid = other.isValid;
            other.yPlane = nullptr; other.uvPlane = nullptr; other.isValid = false;
        }
        return *this;
    }
};
#endif
```

### 3.2 VdecCore.h

```cpp
#ifndef VDEC_CORE_H
#define VDEC_CORE_H
#include "FrameData.h"
#include <functional>
#include <memory>

using FrameCallback = std::function<void(FrameData)>;
using ErrorCallback = std::function<void(const char*)>;
using PerformanceCallback = std::function<void(double, uint32_t, uint32_t)>;

struct VdecConfig {
    uint32_t deviceId = 0, channelId = 0;
    uint32_t inWidth = 1920, inHeight = 1080;
    uint32_t outWidth = 0, outHeight = 0;
    uint32_t pixelFormat = 0;  // 0: YUV420SP, 1: RGB888
    const char* inputFilePath = nullptr;
    uint32_t interval = 0, sendTimes = 1;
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
#endif
```

### 3.3 VdecDecoder.h

```cpp
#ifndef VDEC_DECODER_H
#define VDEC_DECODER_H
#include <QObject>
#include <QString>
#include "../AscendVdec/VdecCore.h"

class VdecDecoder : public QObject {
    Q_OBJECT
public:
    explicit VdecDecoder(QObject* parent = nullptr);
    ~VdecDecoder();
    void setVideoParams(int width, int height);
    void setH264FilePath(const QString& path);
    bool init(int deviceId = 0);
    bool startDecode();
    void stopDecode();
signals:
    void frameReady(FrameData frame);
    void errorOccurred(const QString& msg);
    void finished();
    void performanceUpdated(double fps, uint32_t success, uint32_t fail);
private slots:
    void onFrameReadyFromCore(FrameData frame);
    void onErrorFromCore(const char* msg);
    void onPerformanceFromCore(double fps, uint32_t success, uint32_t fail);
private:
    std::unique_ptr<VdecCore> m_core;
    QString m_filePath;
    int m_width = 1920, m_height = 1080;
    bool m_initialized = false;
};
#endif
```

---

## 四、VdecCore重构要点

### 4.1 消除全局变量 → 类成员

**原代码**:
```cpp
uint32_t g_in_width = 3840;
uint32_t g_in_height = 2160;
uint32_t g_chn_num = 1;
```

**重构后**:
```cpp
class VdecCore::Impl {
    VdecConfig m_config;
    uint32_t m_successCount = 0, m_failCount = 0;
    std::vector<void*> m_outBufferPool;
    pthread_mutex_t m_outBufferPoolLock;
    pthread_t m_sendThread = 0, m_getThread = 0;
    aclrtContext m_context = nullptr;
    FrameCallback m_frameCallback;
    ErrorCallback m_errorCallback;
    PerformanceCallback m_performanceCallback;
};
```

### 4.2 文件I/O → 回调机制

**原代码** (写文件):
```cpp
void save_yuv_file(FILE* fd, hi_video_frame frame) {
    fwrite(outImageBuf, 1, imageSize, fd);
}
```

**重构后** (回调):
```cpp
void VdecCore::Impl::onFrameDecoded(hi_video_frame& frame) {
    uint32_t imageSize = frame.width * frame.height * 3 / 2;
    uint8_t* yPlane = new uint8_t[imageSize / 3 * 2];
    uint8_t* uvPlane = new uint8_t[imageSize / 3];

    aclrtMemcpy(yPlane, imageSize / 3 * 2, frame.virt_addr[0],
                imageSize / 3 * 2, ACL_MEMCPY_DEVICE_TO_HOST);

    FrameData frameData;
    frameData.yPlane = yPlane;
    frameData.uvPlane = uvPlane;
    frameData.width = frame.width;
    frameData.height = frame.height;
    frameData.isValid = true;

    if (m_frameCallback) m_frameCallback(std::move(frameData));
}
```

### 4.3 内存管理

```cpp
// 设备内存
hi_mpi_dvpp_malloc(deviceId, &deviceBuffer, size);
hi_mpi_dvpp_free(deviceBuffer);

// 主机内存 (FrameData析构自动释放)
uint8_t* hostBuffer = new uint8_t[size];
```

---

## 五、VdecDecoder实现

### 5.1 构造函数 (回调适配)

```cpp
VdecDecoder::VdecDecoder(QObject* parent)
    : QObject(parent), m_core(std::make_unique<VdecCore>()) {
    m_core->setFrameCallback([this](FrameData frame) {
        QMetaObject::invokeMethod(this, "onFrameReadyFromCore",
            Qt::QueuedConnection, Q_ARG(FrameData, std::move(frame)));
    });
    m_core->setErrorCallback([this](const char* msg) {
        QMetaObject::invokeMethod(this, "onErrorFromCore",
            Qt::QueuedConnection, Q_ARG(const char*, msg));
    });
}
```

### 5.2 初始化

```cpp
bool VdecDecoder::init(int deviceId) {
    if (m_initialized) return true;
    VdecConfig config;
    config.deviceId = deviceId;
    config.inWidth = m_width;
    config.inHeight = m_height;
    config.inputFilePath = m_filePath.toLocal8Bit().constData();
    m_core->setConfig(config);
    if (!m_core->initialize()) {
        emit errorOccurred("VDEC初始化失败");
        return false;
    }
    m_initialized = true;
    return true;
}
```

---

## 六、CMakeLists.txt

```cmake
cmake_minimum_required(VERSION 3.10)
project(AscendQtVdecSample LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 14)
find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets OpenGL)

if(NOT DEFINED ASCEND_ROOT)
    set(ASCEND_ROOT $ENV{ASCEND_HOME})
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src ${ASCEND_ROOT}/acllib/include)
link_directories(${ASCEND_ROOT}/acllib/lib64)

# AscendVdec核心 (纯C++)
add_library(AscendVdecCore STATIC src/AscendVdec/VdecCore.cpp)
target_include_directories(AscendVdecCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/AscendVdec)
target_link_libraries(AscendVdecCore acl hi_mpi hi_dvpp pthread)

# Widget模块
add_library(Widget STATIC src/Widget/YuvGLWidget.cpp)
target_link_libraries(Widget Qt5::Core Qt5::Gui Qt5::Widgets Qt5::OpenGL)

# Qt适配层
add_library(VdecDecoder STATIC src/VdecDecoder.cpp)
target_include_directories(VdecDecoder PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(VdecDecoder AscendVdecCore Qt5::Core)

# 主程序
add_executable(${PROJECT_NAME} src/main.cpp)
target_link_libraries(${PROJECT_NAME} VdecDecoder Widget Qt5::Widgets)
```

---

## 七、关键技术要点

### 7.1 完全解耦
- VdecCore.h不含Qt头文件
- 可独立编译为静态库
- 纯C++环境可用

### 7.2 线程安全
- VdecCore: pthread + pthread_mutex
- VdecDecoder: QMetaObject::invokeMethod + Qt::QueuedConnection
- MainWindow: connect使用Qt::QueuedConnection

### 7.3 内存所有权转移
```cpp
m_frameCallback(std::move(frameData));  // VdecCore
emit frameReady(std::move(frame));      // VdecDecoder
m_view->setYuvFrame(frame.yPlane, frame.uvPlane, ...);  // MainWindow
// frame离开作用域,内存自动释放
```

### 7.4 错误处理
```cpp
m_errorCallback("aclrtMalloc failed: 123");  // VdecCore
emit errorOccurred(QString::fromLocal8Bit(msg));  // VdecDecoder
QMessageBox::critical(this, "错误", msg);  // MainWindow
```

---

## 八、实施步骤

1. **创建FrameData.h** - 实现移动语义和RAII
2. **实现VdecCore** - 重构Vdec.cpp: 消除全局变量,替换文件I/O为回调
3. **实现VdecDecoder** - C++回调转Qt信号,使用QMetaObject::invokeMethod
4. **更新CMakeLists.txt** - 分层编译,测试静态库生成
5. **集成测试** - 完整编译并测试解码流程

---

## 九、注意事项

- **ACL上下文**: VdecCore线程中需调用 `aclrtSetCurrentContext(m_impl->m_context);`
- **设备内存**: 必须使用 `hi_mpi_dvpp_malloc`,不能用 `aclrtMalloc`
- **YUV格式** (NV12): Y平面(width*height), UV平面(width*height/2), 总大小(width*height*3/2)

---

**文档版本**: 3.0 (极简版)
