#ifndef YUV_GL_WIDGET_H
#define YUV_GL_WIDGET_H

#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QVector>

class YuvGLWidget : public QOpenGLWidget, protected QOpenGLFunctions
{
    Q_OBJECT
public:
    explicit YuvGLWidget(QWidget* parent = nullptr);
    ~YuvGLWidget() override;

public slots:
    void setYuvFrame(const uchar* yData, const uchar* uvData, int width, int height);
    void clearFrame();

signals:
    void frameRendered();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

private:
    void initShaders();
    void initBuffers();
    void updateTexturesIfNeeded();

private:
    QOpenGLShaderProgram* m_program = nullptr;
    QOpenGLBuffer m_vbo;
    QOpenGLVertexArrayObject m_vao;

    GLuint m_texY = 0;
    GLuint m_texUV = 0;

    QVector<uchar> m_yData;
    QVector<uchar> m_uvData;
    int m_frameW = 0;
    int m_frameH = 0;
    bool m_texDirty = false;
};

#endif // YUV_GL_WIDGET_H