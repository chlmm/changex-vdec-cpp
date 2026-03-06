  ✅ 已完成的任务

  1. 创建 FrameData.h - 移动语义和 RAII

  - 位置: /workspace/src/AscendVdec/FrameData.h
  - 特性:
    - 实现移动构造函数和移动赋值运算符
    - 自动内存管理（析构函数释放 yPlane 和 uvPlane）
    - 禁止拷贝构造和拷贝赋值，防止意外复制

  2. 实现 VdecCore - 纯 C++ 核心解耦

  - 头文件: /workspace/src/AscendVdec/VdecCore.h
  - 实现文件: /workspace/src/AscendVdec/VdecCore.cpp
  - 重构要点:
    - ✅ 消除所有全局变量，封装到 VdecCore::Impl 类中
    - ✅ 使用 Pimpl 模式隐藏实现细节
    - ✅ 将文件 I/O 替换为回调机制（FrameCallback、ErrorCallback、PerformanceCallback）
    - ✅ 使用 std::unique_ptr 管理资源
    - ✅ 线程安全的输出缓冲池管理（pthread_mutex）
    - ✅ ACL 上下文管理（线程中调用 aclrtSetCurrentContext）
    - ✅ 设备内存使用 hi_mpi_dvpp_malloc / hi_mpi_dvpp_free
    - ✅ 无 Qt 依赖 - 完全独立的纯 C++ 模块

  3. 实现 VdecDecoder - Qt 适配层

  - 头文件: /workspace/src/VdecDecoder.h
  - 实现文件: /workspace/src/VdecDecoder.cpp
  - 关键特性:
    - ✅ 继承 QObject，使用 Qt 信号槽机制
    - ✅ 使用 QMetaObject::invokeMethod + Qt::QueuedConnection 进行线程桥接
    - ✅ 将 C++ 回调转换为 Qt 信号（frameReady、errorOccurred、performanceUpdated）
    - ✅ 封装配置参数，简化 API 调用

  4. 更新 CMakeLists.txt - 分层编译

  - 位置: /workspace/CMakeLists.txt
  - 分层架构:
  AscendVdecCore (静态库)     ← 纯 C++，无 Qt 依赖
  ↓
  Widget (静态库)               ← Qt OpenGL 组件
  ↓
  VdecDecoder (静态库)           ← Qt 适配层
  ↓
  AscendQtVdecSample (可执行文件)
  - 特性:
    - ✅ 静态库分层编译，依赖关系清晰
    - ✅ AscendVdecCore 不链接任何 Qt 库
    - ✅ 支持 ASCEND_HOME 环境变量检查

  ---
  📁 项目结构

  /workspace/
  ├── back/vdec_sample/src/       # 原始 VDEC 示例代码（参考）
  │   ├── Vdec.h
  │   ├── Vdec.cpp
  │   └── VdecDemo.cpp
  ├── src/                        # 新的主项目
  │   ├── AscendVdec/            # 纯 C++ 核心（无 Qt 依赖）
  │   │   ├── FrameData.h        # 帧数据结构（移动语义）
  │   │   ├── VdecCore.h        # 核心接口
  │   │   └── VdecCore.cpp      # 核心实现（重构自 Vdec.cpp）
  │   ├── Widget/               # Qt 界面组件
  │   │   ├── YuvGLWidget.h
  │   │   └── YuvGLWidget.cpp
  │   ├── VdecDecoder.h         # Qt 适配层
  │   ├── VdecDecoder.cpp
  │   └── main.cpp             # Qt 主程序
  ├── CMakeLists.txt            # 更新的构建脚本
  └── VDEC_模块集成与解耦设计方案.md

  ---
  🔧 编译和运行说明

  前置要求

  1. 安装 CANN SDK（华为昇腾 AI 计算架构）
  2. 设置环境变量：
  export ASCEND_HOME=/path/to/cann
  3. 安装 Qt5 开发环境（Core, Gui, Widgets, OpenGL）

  编译

  cd /workspace
  mkdir -p build
  cd build
  cmake ..
  make -j$(nproc)

  运行

  ./build/AscendQtVdecSample

  ---
  ⚠️ 重要注意事项

  1. ASCEND_HOME 环境变量: 必须设置才能编译和运行
  2. H264 测试文件: 需要准备 H264 裸流文件（如 1920x1080.h264）
  3. 设备内存: VdecCore 使用 hi_mpi_dvpp_malloc 分配设备内存
  4. 线程安全:
    - VdecCore 使用 pthread 和 pthread_mutex
    - VdecDecoder 使用 QMetaObject::invokeMethod + Qt::QueuedConnection
  5. 内存管理:
    - FrameData 使用移动语义，避免深拷贝
    - YuvGLWidget::setYuvFrame 立即复制数据，避免悬垂指针

  ---
  📊 数据流

  VdecCore (pthread 线程)
      ↓ FrameCallback (std::function)
  VdecDecoder (QMetaObject::invokeMethod)
      ↓ Qt::QueuedConnection
  MainWindow (connect)
      ↓ YuvGLWidget::setYuvFrame
  YuvGLWidget (OpenGL 渲染)

  ---
  🎯 设计优势

  1. 完全解耦: VdecCore 不依赖 Qt，可在纯 C++ 环境中使用
  2. 分层清晰: 核心层、适配层、UI 层职责明确
  3. 可复用性: AscendVdecCore 可独立编译为静态库
  4. 线程安全: 多层线程保护，避免竞争条件
  5. 内存高效: 使用移动语义和 RAII，自动资源管理
  6. 易扩展: 回调机制便于添加新功能

  所有代码已按照设计方案实现完成，可以进行编译和测试。如需实际运行，请确保正确配置 CANN 环境和准备 H264 测试文件。