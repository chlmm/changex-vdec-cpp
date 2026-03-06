#include "VdecDecoder.h"
#include "AscendVdec/FrameData.h"
#include <QMetaObject>
#include <QMetaType>
#include <memory>
#include <iostream>

Q_DECLARE_METATYPE(FrameData)
Q_DECLARE_METATYPE(std::shared_ptr<FrameData>)

VdecDecoder::VdecDecoder(QObject* parent)
    : QObject(parent)
    , m_core(std::make_unique<VdecCore>())
{
    // Register custom types for Qt's meta-object system
    qRegisterMetaType<std::shared_ptr<FrameData>>();

    // Set frame callback - bridge from C++ to Qt using QMetaObject::invokeMethod
    m_core->setFrameCallback([this](FrameData frame) {
        auto framePtr = std::make_shared<FrameData>(std::move(frame));
        QMetaObject::invokeMethod(this, "onFrameReadyFromCore",
            Qt::QueuedConnection, Q_ARG(std::shared_ptr<FrameData>, framePtr));
    });

    // Set error callback
    m_core->setErrorCallback([this](const char* msg) {
        QString errorMsg = QString::fromLocal8Bit(msg);
        QMetaObject::invokeMethod(this, "onErrorFromCore",
            Qt::QueuedConnection, Q_ARG(QString, errorMsg));
    });

    // Set performance callback
    m_core->setPerformanceCallback([this](double fps, uint32_t success, uint32_t fail) {
        QMetaObject::invokeMethod(this, "onPerformanceFromCore",
            Qt::QueuedConnection,
            Q_ARG(double, fps),
            Q_ARG(uint32_t, success),
            Q_ARG(uint32_t, fail));
    });
}

VdecDecoder::~VdecDecoder()
{
    stopDecode();
    m_core->cleanup();
}

void VdecDecoder::setVideoParams(int width, int height)
{
    m_width = width;
    m_height = height;
}

void VdecDecoder::setH264FilePath(const QString& path)
{
    m_filePath = path;
}

bool VdecDecoder::init(int deviceId)
{
    if (m_initialized) {
        return true;
    }

    VdecConfig config;
    config.deviceId = deviceId;
    config.channelId = 0;
    config.inWidth = m_width;
    config.inHeight = m_height;
    config.outWidth = 0;  // No resize
    config.outHeight = 0; // No resize
    config.pixelFormat = 0; // YUV420SP
    config.interval = 0;
    config.sendTimes = 1;
    config.inFormat = 0; // H264
    config.inBitwidth = 8;
    config.outWidthStride = (m_width + 15) & ~15; // 16-aligned
    config.outHeightStride = (m_height + 1) & ~1; // 2-aligned
    config.refFrameNum = 8;
    config.displayFrameNum = 2;
    config.allocNum = 20;

    // Keep a std::string copy to ensure the pointer remains valid
    m_filePathStdString = m_filePath.toStdString();
    config.inputFilePath = m_filePathStdString.c_str();

    m_core->setConfig(config);

    if (!m_core->initialize()) {
        std::cout << "[VdecDecoder] Core initialization failed" << std::endl;
        emit errorOccurred("VDEC 初始化失败");
        return false;
    }

    m_initialized = true;
    return true;
}

bool VdecDecoder::startDecode()
{
    if (!m_initialized) {
        std::cout << "[VdecDecoder] Not initialized, cannot start" << std::endl;
        emit errorOccurred("VDEC 未初始化");
        return false;
    }

    if (!m_core->startDecode()) {
        std::cout << "[VdecDecoder] Core startDecode failed" << std::endl;
        emit errorOccurred("启动解码失败");
        return false;
    }

    return true;
}

void VdecDecoder::stopDecode()
{
    if (m_core->isRunning()) {
        m_core->stopDecode();
        emit finished();
    }
}

void VdecDecoder::onFrameReadyFromCore(std::shared_ptr<FrameData> frame)
{
    emit frameReady(frame);
}

void VdecDecoder::onErrorFromCore(const QString& msg)
{
    std::cout << "[VdecDecoder] Error from core:" << msg.toStdString() << std::endl;
    emit errorOccurred(msg);
}

void VdecDecoder::onPerformanceFromCore(double fps, uint32_t success, uint32_t fail)
{
    emit performanceUpdated(fps, success, fail);
}
