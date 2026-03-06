#include <QApplication>
#include <QMainWindow>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QLabel>
#include <iostream>

#include "Widget/YuvGLWidget.h"
#include "VdecDecoder.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr)
        : QMainWindow(parent)
    {
        m_decoder = new VdecDecoder(this);
        m_view = new YuvGLWidget(this);

        auto* central = new QWidget(this);
        auto* vLayout = new QVBoxLayout(central);
        vLayout->addWidget(m_view, 1);

        auto* hLayout = new QHBoxLayout();
        m_btnOpen = new QPushButton("打开 H264 文件", this);
        m_btnPlay = new QPushButton("播放", this);
        m_btnStop = new QPushButton("停止", this);
        m_btnPlay->setEnabled(false);
        m_btnStop->setEnabled(false);

        // 性能统计标签
        m_labelStats = new QLabel("FPS: 0.0 | 成功: 0 | 失败: 0", this);
        m_labelStats->setStyleSheet("QLabel { font-family: monospace; }");

        hLayout->addWidget(m_btnOpen);
        hLayout->addWidget(m_btnPlay);
        hLayout->addWidget(m_btnStop);
        hLayout->addStretch();
        hLayout->addWidget(m_labelStats);

        vLayout->addLayout(hLayout);
        setCentralWidget(central);

        connect(m_btnOpen, &QPushButton::clicked, this, &MainWindow::onOpenFile);
        connect(m_btnPlay, &QPushButton::clicked, this, &MainWindow::onPlay);
        connect(m_btnStop, &QPushButton::clicked, this, &MainWindow::onStop);

        connect(m_decoder, &VdecDecoder::frameReady,
                this, &MainWindow::onFrameReady, Qt::QueuedConnection);
        connect(m_decoder, &VdecDecoder::errorOccurred,
                this, &MainWindow::onError);
        connect(m_decoder, &VdecDecoder::finished,
                this, &MainWindow::onFinished);
        connect(m_decoder, &VdecDecoder::performanceUpdated,
                this, &MainWindow::onPerformanceUpdated, Qt::QueuedConnection);

        resize(960, 540);
        setWindowTitle("Ascend HIAPI VDEC Qt 播放 Demo");
    }

private slots:
    void onOpenFile()
    {
        QString path = QFileDialog::getOpenFileName(
            this, "选择 H264 裸流文件", QString(), "H264 (*.h264 *.264);;All (*.*)");
        if (path.isEmpty()) return;

        m_filePath = path;

        // 简单从文件名推宽高：如 1920x1080.h264
        QFileInfo fi(path);
        int w = 1920, h = 1080;
        bool ok1 = false, ok2 = false;
        auto parts = fi.baseName().split('x');
        if (parts.size() >= 2) {
            w = parts[0].toInt(&ok1);
            h = parts[1].toInt(&ok2);
        }
        if (!ok1 || !ok2) {
            w = 1920; h = 1080;
        }
        m_width = w;
        m_height = h;

        m_btnPlay->setEnabled(true);
        m_btnStop->setEnabled(false);

        QMessageBox::information(this, "信息",
                                 QString("文件: %1\n宽: %2\n高: %3")
                                 .arg(path).arg(w).arg(h));
    }

    void onPlay()
    {
        if (m_filePath.isEmpty()) {
            QMessageBox::warning(this, "警告", "请先选择 H264 文件");
            return;
        }

        m_decoder->setVideoParams(m_width, m_height);
        if (!m_decoder->init(0)) {
            QMessageBox::critical(this, "错误", "VDEC 初始化失败");
            return;
        }
        m_decoder->setH264FilePath(m_filePath);

        if (!m_decoder->startDecode()) {
            QMessageBox::critical(this, "错误", "启动解码失败");
            return;
        }

        m_btnPlay->setEnabled(false);
        m_btnStop->setEnabled(true);
    }

    void onStop()
    {
        m_decoder->stopDecode();
        m_view->clearFrame();
        m_btnPlay->setEnabled(true);
        m_btnStop->setEnabled(false);
    }

    void onFrameReady(std::shared_ptr<FrameData> frame)
    {
        std::cout << "[MainWindow] onFrameReady called, frame: yPlane="
                 << static_cast<const void*>(frame->yPlane) << ", uvPlane="
                 << static_cast<const void*>(frame->uvPlane) << ", width="
                 << frame->width << ", height=" << frame->height << std::endl;
        // frame 内部指针在此处有效，立即拷到 YuvGLWidget 内部 buffer 中
        m_view->setYuvFrame(frame->yPlane, frame->uvPlane, frame->width, frame->height);
        std::cout << "[MainWindow] setYuvFrame called" << std::endl;
        // FrameData 析构时会释放 yPlane/uvPlane
    }

    void onFinished()
    {
        QMessageBox::information(this, "信息", "播放结束");
        m_btnPlay->setEnabled(true);
        m_btnStop->setEnabled(false);
    }

    void onError(const QString& msg)
    {
        QMessageBox::critical(this, "错误", msg);
    }

    void onPerformanceUpdated(double fps, uint32_t successCount, uint32_t failCount)
    {
        m_labelStats->setText(QString("FPS: %1 | 成功: %2 | 失败: %3")
                             .arg(fps, 0, 'f', 1)
                             .arg(successCount)
                             .arg(failCount));
    }

private:
    VdecDecoder* m_decoder = nullptr;
    YuvGLWidget* m_view = nullptr;

    QPushButton* m_btnOpen = nullptr;
    QPushButton* m_btnPlay = nullptr;
    QPushButton* m_btnStop = nullptr;
    QLabel* m_labelStats = nullptr;

    QString m_filePath;
    int m_width = 0;
    int m_height = 0;
};

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    if (!qEnvironmentVariableIsSet("ASCEND_HOME")) {
        QMessageBox::critical(nullptr, "错误",
                              "ASCEND_HOME 未设置，请先配置 CANN 环境变量");
        return 1;
    }

    MainWindow w;
    w.show();
    return app.exec();
}

#include "main.moc"