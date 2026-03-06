#include "YuvGLWidget.h"
#include <iostream>
#include <cstring>

YuvGLWidget::YuvGLWidget(QWidget* parent)
    : QOpenGLWidget(parent)
{
    setMinimumSize(320, 240);
}

YuvGLWidget::~YuvGLWidget()
{
    makeCurrent();
    delete m_program;
    if (m_texY)  glDeleteTextures(1, &m_texY);
    if (m_texUV) glDeleteTextures(1, &m_texUV);
    doneCurrent();
}

void YuvGLWidget::setYuvFrame(const uchar* yData, const uchar* uvData, int width, int height)
{
    std::cout << "[setYuvFrame] called with yData:" << static_cast<const void*>(yData)
             << " uvData:" << static_cast<const void*>(uvData) << " width:" << width << " height:" << height << std::endl;

    if (!yData || !uvData || width <= 0 || height <= 0) {
        std::cout << "[setYuvFrame] Invalid parameters, returning" << std::endl;
        return;
    }

    // Debug: Check if data is valid
    static int frameCount = 0;
    frameCount++;
    if (frameCount <= 5) {
        std::cout << "[Frame" << frameCount << "] Y:" << static_cast<const void*>(yData) << " UV:" << static_cast<const void*>(uvData)
                 << " size:" << width << "x" << height << std::endl;
    }

    // Resize and copy Y data
    m_yData.resize(width * height);
    memcpy(m_yData.data(), yData, width * height);
    std::cout << "[setYuvFrame] Copied Y plane, size:" << width * height << std::endl;

    // Resize and copy UV data (NV12 format: UV interleaved)
    m_uvData.resize((width * height) / 2);
    memcpy(m_uvData.data(), uvData, (width * height) / 2);
    std::cout << "[setYuvFrame] Copied UV plane, size:" << (width * height) / 2 << std::endl;

    m_frameW = width;
    m_frameH = height;
    m_texDirty = true;
    std::cout << "[setYuvFrame] Calling update()" << std::endl;
    update();
}

void YuvGLWidget::clearFrame()
{
    m_yData.clear();
    m_uvData.clear();
    m_frameW = m_frameH = 0;
    m_texDirty = true;
    update();
}

void YuvGLWidget::initializeGL()
{
    initializeOpenGLFunctions();
    std::cout << "[GL] Version:" << reinterpret_cast<const char*>(glGetString(GL_VERSION)) << std::endl;
    std::cout << "[GL] Vendor:" << reinterpret_cast<const char*>(glGetString(GL_VENDOR)) << std::endl;
    std::cout << "[GL] Renderer:" << reinterpret_cast<const char*>(glGetString(GL_RENDERER)) << std::endl;

    initShaders();
    initBuffers();

    glGenTextures(1, &m_texY);
    glGenTextures(1, &m_texUV);
    std::cout << "[GL] Generated textures: Y=" << m_texY << " UV=" << m_texUV << std::endl;

    glBindTexture(GL_TEXTURE_2D, m_texY);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(GL_TEXTURE_2D, m_texUV);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    std::cout << "[GL] Texture parameters set" << std::endl;
}

void YuvGLWidget::resizeGL(int w, int h)
{
    glViewport(0, 0, w, h);
}

void YuvGLWidget::paintGL()
{
    std::cout << "[paintGL] Called, m_program:" << m_program << " frameW:" << m_frameW << " frameH:" << m_frameH << std::endl;

    glClear(GL_COLOR_BUFFER_BIT);

    if (!m_program) {
        std::cout << "[paintGL] No shader program, returning" << std::endl;
        return;
    }
    if (m_frameW <= 0 || m_frameH <= 0) {
        std::cout << "[paintGL] Invalid frame dimensions, returning" << std::endl;
        return;
    }

    std::cout << "[paintGL] Updating textures..." << std::endl;
    updateTexturesIfNeeded();

    std::cout << "[paintGL] Binding program and VAO..." << std::endl;
    m_program->bind();
    m_vao.bind();

    std::cout << "[paintGL] Setting up textures..." << std::endl;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_texY);
    m_program->setUniformValue("y_texture", 0);
    std::cout << "[paintGL] Y texture bound to unit 0" << std::endl;

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_texUV);
    m_program->setUniformValue("uv_texture", 1);
    std::cout << "[paintGL] UV texture bound to unit 1" << std::endl;

    std::cout << "[paintGL] Drawing triangle fan..." << std::endl;
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);

    m_vao.release();
    m_program->release();
    emit frameRendered();

    std::cout << "[paintGL] Finished painting" << std::endl;
}

void YuvGLWidget::initShaders()
{
    std::cout << "[Shaders] Initializing shaders..." << std::endl;

    const char* vsrc =
        "#version 140\n"
        "attribute vec3 aPos;\n"
        "attribute vec2 aTex;\n"
        "varying vec2 vTex;\n"
        "void main() {\n"
        "  gl_Position = vec4(aPos, 1.0);\n"
        "  vTex = aTex;\n"
        "}\n";

    const char* fsrc =
        "#version 140\n"
        "varying vec2 vTex;\n"
        "uniform sampler2D y_texture;\n"
        "uniform sampler2D uv_texture;\n"
        "void main() {\n"
        "  float y = texture2D(y_texture, vTex).r;\n"
        "  float u = texture2D(uv_texture, vTex).r - 0.5;\n"
        "  float v = texture2D(uv_texture, vTex).a - 0.5;\n"
        "  vec3 rgb = vec3(\n"
        "      y + 1.402 * v,\n"
        "      y - 0.344 * u - 0.714 * v,\n"
        "      y + 1.772 * u);\n"
        "  gl_FragColor = vec4(rgb, 1.0);\n"
        "}\n";

    m_program = new QOpenGLShaderProgram(this);
    if (!m_program->addShaderFromSourceCode(QOpenGLShader::Vertex, vsrc)) {
        qWarning() << "Vertex shader error:" << m_program->log();
    } else {
        std::cout << "[Shaders] Vertex shader compiled successfully" << std::endl;
    }
    if (!m_program->addShaderFromSourceCode(QOpenGLShader::Fragment, fsrc)) {
        qWarning() << "Fragment shader error:" << m_program->log();
    } else {
        std::cout << "[Shaders] Fragment shader compiled successfully" << std::endl;
    }
    if (!m_program->link()) {
        qWarning() << "Shader link error:" << m_program->log();
    } else {
        std::cout << "[Shaders] Shader program linked successfully" << std::endl;
    }

    // Check attribute locations
    int posLoc = m_program->attributeLocation("aPos");
    int texLoc = m_program->attributeLocation("aTex");
    std::cout << "[Shaders] aPos location:" << posLoc << " aTex location:" << texLoc << std::endl;
}

void YuvGLWidget::initBuffers()
{
    std::cout << "[Buffers] Initializing VBO and VAO..." << std::endl;

    GLfloat vertices[] = {
        // pos        // tex
        -1.f, -1.f, 0.f,   0.f, 1.f,
         1.f, -1.f, 0.f,   1.f, 1.f,
         1.f,  1.f, 0.f,   1.f, 0.f,
        -1.f,  1.f, 0.f,   0.f, 0.f
    };

    m_vao.create();
    m_vao.bind();
    std::cout << "[Buffers] VAO created and bound" << std::endl;

    m_vbo.create();
    m_vbo.bind();
    m_vbo.allocate(vertices, sizeof(vertices));
    std::cout << "[Buffers] VBO created and allocated, size:" << sizeof(vertices) << std::endl;

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          5 * sizeof(GLfloat), reinterpret_cast<void*>(0));
    std::cout << "[Buffers] Vertex attribute 0 enabled (position)" << std::endl;

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE,
                          5 * sizeof(GLfloat), reinterpret_cast<void*>(3 * sizeof(GLfloat)));
    std::cout << "[Buffers] Vertex attribute 1 enabled (texture coords)" << std::endl;

    m_vao.release();
    std::cout << "[Buffers] VAO released, initialization complete" << std::endl;
}

void YuvGLWidget::updateTexturesIfNeeded()
{
    std::cout << "[TextureUpdate] texDirty:" << m_texDirty << " frameW:" << m_frameW << " frameH:" << m_frameH << std::endl;

    if (!m_texDirty || m_frameW <= 0 || m_frameH <= 0) {
        std::cout << "[TextureUpdate] Skipping update (dirty=" << m_texDirty << ")" << std::endl;
        return;
    }

    static int uploadCount = 0;
    uploadCount++;

    std::cout << "[TextureUpdate] Uploading texture" << uploadCount << std::endl;
    std::cout << "[TextureUpdate] Y texture: size=" << m_frameW << "x" << m_frameH << " data ptr=" << static_cast<const void*>(m_yData.constData()) << std::endl;
    std::cout << "[TextureUpdate] UV texture: size=" << m_frameW/2 << "x" << m_frameH/2 << " data ptr=" << static_cast<const void*>(m_uvData.constData()) << std::endl;

    glBindTexture(GL_TEXTURE_2D, m_texY);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE,
                 m_frameW, m_frameH, 0, GL_LUMINANCE,
                 GL_UNSIGNED_BYTE, m_yData.constData());
    std::cout << "[TextureUpdate] Y texture uploaded" << std::endl;

    glBindTexture(GL_TEXTURE_2D, m_texUV);
    // NV12 UV plane: interleaved UVUV... format, use LUMINANCE_ALPHA to get U as R and V as A
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA,
                 m_frameW / 2, m_frameH / 2, 0, GL_LUMINANCE_ALPHA,
                 GL_UNSIGNED_BYTE, m_uvData.constData());
    std::cout << "[TextureUpdate] UV texture uploaded" << std::endl;

    m_texDirty = false;
    std::cout << "[TextureUpdate] Texture update complete" << std::endl;

    // Sample Y and UV data values
    if (uploadCount <= 3) {
        std::cout << "[Texture upload" << uploadCount << "] Y:" << m_frameW << "x" << m_frameH
                 << " UV:" << m_frameW / 2 << "x" << m_frameH / 2 << std::endl;
        if (m_yData.size() > 0) {
            std::cout << "[Texture upload" << uploadCount << "] Sample Y values at corners: TL=" << static_cast<int>(m_yData[0])
                     << " TR=" << static_cast<int>(m_yData[m_frameW-1])
                     << " BL=" << static_cast<int>(m_yData[(m_frameH-1)*m_frameW])
                     << " BR=" << static_cast<int>(m_yData[m_frameH*m_frameW-1]) << std::endl;
        }
        if (m_uvData.size() > 0) {
            std::cout << "[Texture upload" << uploadCount << "] Sample UV values: [0]=" << static_cast<int>(m_uvData[0])
                     << " [1]=" << static_cast<int>(m_uvData[1]) << std::endl;
        }
    }
}