#ifndef VDEC_DECODER_H
#define VDEC_DECODER_H

#include <QObject>
#include <QString>
#include <memory>
#include <vector>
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
    void frameReady(std::shared_ptr<FrameData> frame);
    void errorOccurred(const QString& msg);
    void finished();
    void performanceUpdated(double fps, uint32_t successCount, uint32_t failCount);

private slots:
    void onFrameReadyFromCore(std::shared_ptr<FrameData> frame);
    void onErrorFromCore(const QString& msg);
    void onPerformanceFromCore(double fps, uint32_t success, uint32_t fail);

private:
    std::unique_ptr<VdecCore> m_core;
    QString m_filePath;
    std::string m_filePathStdString;  // Keep a copy to avoid dangling pointer
    int m_width = 1920;
    int m_height = 1080;
    bool m_initialized = false;
};

#endif // VDEC_DECODER_H
