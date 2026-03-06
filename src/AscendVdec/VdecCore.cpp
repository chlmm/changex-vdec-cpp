/**
 *  Copyright [2021] Huawei Technologies Co., Ltd
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "VdecCore.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>
#include <pthread.h>
#include <sys/time.h>
#include <sys/prctl.h>
#include <unistd.h>
#include <vector>
#include <iostream>

#include "acl.h"
#include "acl_rt.h"
#include "hi_dvpp.h"

// Pimpl implementation
class VdecCore::Impl {
public:
    Impl()
        : m_initialized(false)
        , m_running(false)
        , m_successCount(0)
        , m_failCount(0)
        , m_context(nullptr)
        , m_runMode(ACL_HOST)
        , m_startTime(0)
        , m_endTime(0)
        , m_startTimeGlobal(0)
    {
        pthread_mutex_init(&m_outBufferPoolLock, nullptr);
    }

    ~Impl()
    {
        cleanup();
        pthread_mutex_destroy(&m_outBufferPoolLock);
    }

    VdecConfig m_config;
    FrameCallback m_frameCallback;
    ErrorCallback m_errorCallback;
    PerformanceCallback m_performanceCallback;

    bool m_initialized;
    bool m_running;
    uint32_t m_successCount;
    uint32_t m_failCount;

    // Output buffer pool
    std::vector<void*> m_outBufferPool;
    pthread_mutex_t m_outBufferPoolLock;

    // Threads
    pthread_t m_sendThread = 0;
    pthread_t m_getThread = 0;
    uint32_t m_sendExitState = 0;
    uint32_t m_getExitState = 0;
    uint32_t m_globalExit = 0;

    // ACL context
    aclrtContext m_context;
    aclrtRunMode m_runMode;

    // Timing
    uint64_t m_startTime;
    uint64_t m_endTime;
    uint64_t m_startTimeGlobal;

    // Frame data
    uint8_t* m_frameAddr[9999];
    uint32_t m_frameLen[9999];

    bool initialize();
    bool startDecode();
    void stopDecode();
    void cleanup();

    // Thread functions
    void* sendStreamThread();
    void* getPicThread();

    // Static thread wrappers for pthread_create
    static void* sendStreamThreadWrapper(void* arg);
    static void* getPicThreadWrapper(void* arg);

    // Helper functions
    void getEveryFrame(uint8_t* inputFileBuf, uint32_t* frameCount, uint32_t fileSize,
                       hi_payload_type type, uint8_t* dataDev);
    void getCurrentTimeUs(uint64_t& timeUs);
    void delayExec(uint64_t execTime, int32_t seconds);
    bool vdecCreate();
    void vdecDestroy();
    void onFrameDecoded(hi_video_frame& frame);
};

// Static thread wrapper implementations
void* VdecCore::Impl::sendStreamThreadWrapper(void* arg) {
    return static_cast<Impl*>(arg)->sendStreamThread();
}

void* VdecCore::Impl::getPicThreadWrapper(void* arg) {
    return static_cast<Impl*>(arg)->getPicThread();
}

VdecCore::VdecCore()
    : m_impl(std::make_unique<Impl>())
{
}

VdecCore::~VdecCore()
{
    cleanup();
}

void VdecCore::setConfig(const VdecConfig& config)
{
    m_impl->m_config = config;
}

void VdecCore::setFrameCallback(FrameCallback cb)
{
    m_impl->m_frameCallback = std::move(cb);
}

void VdecCore::setErrorCallback(ErrorCallback cb)
{
    m_impl->m_errorCallback = std::move(cb);
}

void VdecCore::setPerformanceCallback(PerformanceCallback cb)
{
    m_impl->m_performanceCallback = std::move(cb);
}

bool VdecCore::initialize()
{
    return m_impl->initialize();
}

bool VdecCore::startDecode()
{
    return m_impl->startDecode();
}

void VdecCore::stopDecode()
{
    m_impl->stopDecode();
}

void VdecCore::cleanup()
{
    m_impl->cleanup();
}

bool VdecCore::isRunning() const
{
    return m_impl->m_running;
}

uint32_t VdecCore::getSuccessCount() const
{
    return m_impl->m_successCount;
}

uint32_t VdecCore::getFailCount() const
{
    return m_impl->m_failCount;
}

// Impl implementation
bool VdecCore::Impl::initialize()
{
    if (m_initialized) {
        return true;
    }

    // Initialize ACL
    aclError aclRet = aclInit(nullptr);
    if (aclRet != ACL_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "aclInit failed, error code = %d", aclRet);
            m_errorCallback(errorMsg);
        }
        return false;
    }

    aclRet = aclrtSetDevice(m_config.deviceId);
    if (aclRet != ACL_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "aclrtSetDevice %u failed, error code = %d",
                     m_config.deviceId, aclRet);
            m_errorCallback(errorMsg);
        }
        aclFinalize();
        return false;
    }

    aclRet = aclrtCreateContext(&m_context, m_config.deviceId);
    if (aclRet != ACL_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "aclrtCreateContext failed, error code = %d", aclRet);
            m_errorCallback(errorMsg);
        }
        aclrtResetDevice(m_config.deviceId);
        aclFinalize();
        return false;
    }

    int32_t ret = hi_mpi_sys_init();
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_sys_init failed, error code = %x", ret);
            m_errorCallback(errorMsg);
        }
        aclrtDestroyContext(m_context);
        aclrtResetDevice(m_config.deviceId);
        aclFinalize();
        return false;
    }

    aclRet = aclrtGetRunMode(&m_runMode);
    if (aclRet != ACL_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "aclrtGetRunMode failed, error code = %d", aclRet);
            m_errorCallback(errorMsg);
        }
        hi_mpi_sys_exit();
        aclrtDestroyContext(m_context);
        aclrtResetDevice(m_config.deviceId);
        aclFinalize();
        return false;
    }

    // Create VDEC channel
    if (!vdecCreate()) {
        hi_mpi_sys_exit();
        aclrtDestroyContext(m_context);
        aclrtResetDevice(m_config.deviceId);
        aclFinalize();
        return false;
    }

    m_initialized = true;
    return true;
}

bool VdecCore::Impl::vdecCreate()
{
    int32_t ret = HI_SUCCESS;
    hi_vdec_chn_attr chnAttr{};
    hi_data_bit_width bitWidth = (m_config.inBitwidth == 10) ? HI_DATA_BIT_WIDTH_10 : HI_DATA_BIT_WIDTH_8;

    chnAttr.type = (m_config.inFormat == 0) ? HI_PT_H264 : HI_PT_H265;
    chnAttr.mode = HI_VDEC_SEND_MODE_FRAME;
    chnAttr.pic_width = m_config.inWidth;
    chnAttr.pic_height = m_config.inHeight;
    chnAttr.stream_buf_size = m_config.inWidth * m_config.inHeight * 3 / 2;
    chnAttr.frame_buf_cnt = m_config.refFrameNum + m_config.displayFrameNum + 1;

    hi_pic_buf_attr buf_attr{m_config.inWidth, m_config.inHeight, 0,
                             bitWidth, HI_PIXEL_FORMAT_YUV_SEMIPLANAR_420, HI_COMPRESS_MODE_NONE};
    chnAttr.frame_buf_size = hi_vdec_get_pic_buf_size(chnAttr.type, &buf_attr);

    chnAttr.video_attr.ref_frame_num = m_config.refFrameNum;
    chnAttr.video_attr.temporal_mvp_en = HI_TRUE;
    chnAttr.video_attr.tmv_buf_size = hi_vdec_get_tmv_buf_size(chnAttr.type,
                                                                 m_config.inWidth, m_config.inHeight);

    ret = hi_mpi_vdec_create_chn(m_config.channelId, &chnAttr);
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_create_chn Fail, ret = %x", ret);
            m_errorCallback(errorMsg);
        }
        return false;
    }

    hi_vdec_chn_param chnParam;
    ret = hi_mpi_vdec_get_chn_param(m_config.channelId, &chnParam);
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_get_chn_param Fail, ret = %x", ret);
            m_errorCallback(errorMsg);
        }
        hi_mpi_vdec_destroy_chn(m_config.channelId);
        return false;
    }

    chnParam.video_param.dec_mode = HI_VIDEO_DEC_MODE_IPB;
    chnParam.video_param.compress_mode = HI_COMPRESS_MODE_HFBC;
    chnParam.video_param.video_format = HI_VIDEO_FORMAT_TILE_64x16;
    chnParam.display_frame_num = m_config.displayFrameNum;
    chnParam.video_param.out_order = HI_VIDEO_OUT_ORDER_DISPLAY;

    ret = hi_mpi_vdec_set_chn_param(m_config.channelId, &chnParam);
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_set_chn_param Fail, ret = %x", ret);
            m_errorCallback(errorMsg);
        }
        hi_mpi_vdec_destroy_chn(m_config.channelId);
        return false;
    }

    ret = hi_mpi_vdec_start_recv_stream(m_config.channelId);
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_start_recv_stream Fail, ret = %x", ret);
            m_errorCallback(errorMsg);
        }
        hi_mpi_vdec_destroy_chn(m_config.channelId);
        return false;
    }

    return true;
}

void VdecCore::Impl::vdecDestroy()
{
    int32_t ret = hi_mpi_vdec_stop_recv_stream(m_config.channelId);
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_stop_recv_stream Fail, ret = %x", ret);
            m_errorCallback(errorMsg);
        }
    }

    ret = hi_mpi_vdec_destroy_chn(m_config.channelId);
    if (ret != HI_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_destroy_chn Fail, ret = %x", ret);
            m_errorCallback(errorMsg);
        }
    }

    // Release output buffer pool
    while (!m_outBufferPool.empty()) {
        void* outBuffer = m_outBufferPool.back();
        m_outBufferPool.pop_back();
        hi_mpi_dvpp_free(outBuffer);
    }
}

bool VdecCore::Impl::startDecode()
{
    if (!m_initialized || m_running) {
        return false;
    }

    m_running = true;
    m_sendExitState = 0;
    m_getExitState = 0;
    m_globalExit = 0;
    m_successCount = 0;
    m_failCount = 0;

    // Create send thread
    int32_t ret = pthread_create(&m_sendThread, nullptr, sendStreamThreadWrapper, this);
    if (ret != 0) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "create send stream thread Fail, ret = %d", ret);
            m_errorCallback(errorMsg);
        }
        m_running = false;
        return false;
    }

    // Create get thread
    ret = pthread_create(&m_getThread, nullptr, getPicThreadWrapper, this);
    if (ret != 0) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "create get pic thread Fail, ret = %d", ret);
            m_errorCallback(errorMsg);
        }
        m_sendExitState = 1;
        m_globalExit = 1;
        pthread_join(m_sendThread, nullptr);
        m_running = false;
        return false;
    }

    return true;
}

void VdecCore::Impl::stopDecode()
{
    if (!m_running) {
        return;
    }

    m_sendExitState = 1;
    m_getExitState = 1;
    m_globalExit = 1;

    if (m_sendThread != 0) {
        pthread_join(m_sendThread, nullptr);
        m_sendThread = 0;
    }

    if (m_getThread != 0) {
        pthread_join(m_getThread, nullptr);
        m_getThread = 0;
    }

    m_running = false;
}

void VdecCore::Impl::cleanup()
{
    stopDecode();
    vdecDestroy();

    if (m_context) {
        hi_mpi_sys_exit();
        aclrtDestroyContext(m_context);
        aclrtResetDevice(m_config.deviceId);
        aclFinalize();
        m_context = nullptr;
    }

    m_initialized = false;
}

void* VdecCore::Impl::sendStreamThread()
{
    prctl(PR_SET_NAME, "VdecSendStream", 0, 0, 0);

    aclError aclRet = aclrtSetCurrentContext(m_context);
    if (aclRet != ACL_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "set current context failed, error code = %d", aclRet);
            m_errorCallback(errorMsg);
        }
        return (void*)(HI_FAILURE);
    }


    // Open input file
    FILE* fpInputFile = fopen(m_config.inputFilePath, "rb");
    if (fpInputFile == nullptr) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "Can't open file %s", m_config.inputFilePath);
            m_errorCallback(errorMsg);
        }
        return (void*)(HI_FAILURE);
    }

    // Calculate file size
    fseek(fpInputFile, 0, SEEK_END);
    uint32_t fileSize = ftell(fpInputFile);
    fseek(fpInputFile, 0, SEEK_SET);

    // Alloc buffer for input stream
    uint8_t* inputFileBuf = (uint8_t*)malloc(fileSize);
    if (inputFileBuf == nullptr) {
        fclose(fpInputFile);
        if (m_errorCallback) {
            m_errorCallback("Malloc InputFile Buffer Fail");
        }
        return (void*)(HI_FAILURE);
    }

    // Read input stream
    uint32_t readLen = fread(inputFileBuf, 1, fileSize, fpInputFile);
    if (readLen != fileSize) {
        fclose(fpInputFile);
        free(inputFileBuf);
        if (m_errorCallback) {
            m_errorCallback("Read InputFile Fail");
        }
        return (void*)(HI_FAILURE);
    }

    uint8_t* dataDev = nullptr;
    int32_t ret = HI_SUCCESS;

    if (m_runMode == ACL_HOST) {
        ret = hi_mpi_dvpp_malloc(m_config.deviceId, (void**)&dataDev, fileSize);
        if (ret != 0) {
            fclose(fpInputFile);
            free(inputFileBuf);
            if (m_errorCallback) {
                char errorMsg[256];
                snprintf(errorMsg, sizeof(errorMsg), "Malloc device memory %u failed", fileSize);
                m_errorCallback(errorMsg);
            }
            return (void*)(HI_FAILURE);
        }

        ret = aclrtMemcpy(dataDev, fileSize, inputFileBuf, fileSize, ACL_MEMCPY_HOST_TO_DEVICE);
        if (ret != ACL_SUCCESS) {
            fclose(fpInputFile);
            free(inputFileBuf);
            hi_mpi_dvpp_free(dataDev);
            if (m_errorCallback) {
                char errorMsg[256];
                snprintf(errorMsg, sizeof(errorMsg), "Copy host memcpy to device failed, error code = %d", ret);
                m_errorCallback(errorMsg);
            }
            return (void*)(HI_FAILURE);
        }
    }

    uint32_t frameCount = 0;
    hi_payload_type type = (m_config.inFormat == 0) ? HI_PT_H264 : HI_PT_H265;
    getEveryFrame(inputFileBuf, &frameCount, fileSize, type, dataDev);

    // Allocate output buffer pool
    void* outBuffer = nullptr;
    uint32_t outBufferSize = 0;

    if ((m_config.pixelFormat == 0) || (m_config.pixelFormat == 1)) {
        outBufferSize = m_config.outWidthStride * m_config.outHeightStride * 3 / 2;
    } else {
        outBufferSize = m_config.outWidthStride * m_config.outHeightStride;
    }

    for (uint32_t i = 0; i < m_config.allocNum; i++) {
        ret = hi_mpi_dvpp_malloc(m_config.deviceId, &outBuffer, outBufferSize);
        if (ret != HI_SUCCESS) {
            fclose(fpInputFile);
            free(inputFileBuf);
            if (m_runMode == ACL_HOST) {
                hi_mpi_dvpp_free(dataDev);
            }
            if (m_errorCallback) {
                m_errorCallback("hi_mpi_dvpp_malloc failed");
            }
            return (void*)(HI_FAILURE);
        }
        pthread_mutex_lock(&m_outBufferPoolLock);
        m_outBufferPool.push_back(outBuffer);
        pthread_mutex_unlock(&m_outBufferPoolLock);
    }

    getCurrentTimeUs(m_startTimeGlobal);
    delayExec(0, 1);  // Delay 1 second
    getCurrentTimeUs(m_startTime);

    // Start send stream
    hi_vdec_stream stream;
    hi_vdec_pic_info outPicInfo;
    uint32_t readCount = 0;
    hi_pixel_format outFormat = HI_PIXEL_FORMAT_YUV_SEMIPLANAR_420;
    uint64_t currentSendTime = 0;
    uint64_t lastSendTime = 0;
    uint32_t circleTimes = 0;
    uint32_t sendOneFrameCnt = 0;
    int32_t timeOut = 1000;

    switch (m_config.pixelFormat) {
        case 0:
            outFormat = HI_PIXEL_FORMAT_YUV_SEMIPLANAR_420;
            break;
        case 1:
            outFormat = HI_PIXEL_FORMAT_YVU_SEMIPLANAR_420;
            break;
        case 2:
            outFormat = HI_PIXEL_FORMAT_RGB_888;
            break;
        case 3:
            outFormat = HI_PIXEL_FORMAT_BGR_888;
            break;
        default:
            break;
    }

    getCurrentTimeUs(currentSendTime);

    while (1) {
        if (m_sendExitState == 1) {
            break;
        }

        stream.pts = currentSendTime + m_config.interval;
        stream.addr = m_frameAddr[readCount];
        stream.len = m_frameLen[readCount];
        stream.end_of_frame = HI_TRUE;
        stream.end_of_stream = HI_FALSE;

        outPicInfo.width = m_config.outWidth;
        outPicInfo.height = m_config.outHeight;
        outPicInfo.width_stride = m_config.outWidthStride;
        outPicInfo.height_stride = m_config.outHeightStride;
        outPicInfo.pixel_format = outFormat;

        // Get output buffer from pool
        int32_t mallocCount = 0;
        int32_t tryTimes = 20000;
        while (m_sendExitState == 0) {
            mallocCount++;
            pthread_mutex_lock(&m_outBufferPoolLock);
            if (!m_outBufferPool.empty()) {
                outBuffer = m_outBufferPool.back();
                m_outBufferPool.pop_back();
                pthread_mutex_unlock(&m_outBufferPoolLock);
                break;
            } else {
                pthread_mutex_unlock(&m_outBufferPoolLock);
                usleep(1000);
            }

            if (mallocCount >= tryTimes) {
                mallocCount = 0;
            }
        }

        stream.need_display = HI_TRUE;
        outPicInfo.vir_addr = (uint64_t)outBuffer;
        outPicInfo.buffer_size = outBufferSize;

        readCount = (readCount + 1) % frameCount;
        if (readCount == 0) {
            circleTimes++;
        }

        getCurrentTimeUs(currentSendTime);
        if ((currentSendTime - lastSendTime) < m_config.interval) {
            usleep(m_config.interval - (currentSendTime - lastSendTime));
        }
        getCurrentTimeUs(lastSendTime);

        do {
            sendOneFrameCnt++;
            ret = hi_mpi_vdec_send_stream(m_config.channelId, &stream, &outPicInfo, timeOut);
            if (sendOneFrameCnt > 30) {
                // Reset channel on timeout
                hi_mpi_vdec_stop_recv_stream(m_config.channelId);
                hi_mpi_vdec_reset_chn(m_config.channelId);
                hi_mpi_vdec_start_recv_stream(m_config.channelId);
                sendOneFrameCnt = 0;
                break;
            }
        } while (ret == HI_ERR_VDEC_BUF_FULL);

        if (ret != HI_SUCCESS) {
            if (m_errorCallback) {
                char errorMsg[256];
                snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_send_stream Fail, Error Code = %x", ret);
                m_errorCallback(errorMsg);
            }
            break;
        } else {
            sendOneFrameCnt = 0;
            if ((m_config.sendTimes != 0) && (circleTimes >= m_config.sendTimes)) {
                break;
            }
        }
    }

    // Send stream end flag
    stream.addr = nullptr;
    stream.len = 0;
    stream.end_of_frame = HI_FALSE;
    stream.end_of_stream = HI_TRUE;
    outPicInfo.vir_addr = 0;
    outPicInfo.buffer_size = 0;
    hi_mpi_vdec_send_stream(m_config.channelId, &stream, &outPicInfo, -1);

    fclose(fpInputFile);
    free(inputFileBuf);
    if (m_runMode == ACL_HOST) {
        hi_mpi_dvpp_free(dataDev);
    }

    return (void*)HI_SUCCESS;
}

void* VdecCore::Impl::getPicThread()
{
    prctl(PR_SET_NAME, "VdecGetPic", 0, 0, 0);

    aclError aclRet = aclrtSetCurrentContext(m_context);
    if (aclRet != ACL_SUCCESS) {
        if (m_errorCallback) {
            char errorMsg[256];
            snprintf(errorMsg, sizeof(errorMsg), "set current context failed, error code = %d", aclRet);
            m_errorCallback(errorMsg);
        }
        m_getExitState = 1;
        return (void*)(HI_FAILURE);
    }

    int32_t ret = HI_SUCCESS;
    hi_video_frame_info frame;
    hi_vdec_stream stream;
    int32_t decResult = 0;
    void* outputBuffer = nullptr;
    int32_t successCnt = 0;
    int32_t failCnt = 0;
    int32_t timeOut = 1000;
    hi_vdec_supplement_info stSupplement{};

    while (1) {
        if (m_getExitState == 1) {
            break;
        }

        ret = hi_mpi_vdec_get_frame(m_config.channelId, &frame, &stSupplement, &stream, timeOut);
        if (ret == HI_SUCCESS) {
            getCurrentTimeUs(m_endTime);
            outputBuffer = (void*)frame.v_frame.virt_addr[0];
            decResult = frame.v_frame.frame_flag;

            if (decResult == 0) {
                successCnt++;
                m_successCount++;
                onFrameDecoded(frame.v_frame);
            } else if (decResult == 1) {
                failCnt++;
                m_failCount++;
            }

            if (outputBuffer != nullptr) {
                pthread_mutex_lock(&m_outBufferPoolLock);
                m_outBufferPool.push_back(outputBuffer);
                pthread_mutex_unlock(&m_outBufferPoolLock);
            }

            ret = hi_mpi_vdec_release_frame(m_config.channelId, &frame);
            if (ret != HI_SUCCESS) {
                if (m_errorCallback) {
                    char errorMsg[256];
                    snprintf(errorMsg, sizeof(errorMsg), "hi_mpi_vdec_release_frame Fail, Error Code = %x", ret);
                    m_errorCallback(errorMsg);
                }
            }

            // Update performance callback
            uint64_t diffTime = m_endTime - m_startTime;
            if (diffTime > 0) {
                double fps = ((double)(successCnt + failCnt) * 1000000.0) / diffTime;
                if (m_performanceCallback) {
                    m_performanceCallback(fps, m_successCount, m_failCount);
                }
            }
        } else {
            usleep(500);
        }
    }

    return (void*)HI_SUCCESS;
}

void VdecCore::Impl::onFrameDecoded(hi_video_frame& frame)
{
    if (!m_frameCallback) {
        return;
    }

    uint32_t imageSize = frame.width * frame.height * 3 / 2;
    uint32_t outWidthStride = frame.width_stride[0];
    uint32_t outHeightStride = frame.height_stride[0];

    uint8_t* yPlane = new uint8_t[imageSize / 3 * 2];
    uint8_t* uvPlane = new uint8_t[imageSize / 3];

    if (m_runMode == ACL_HOST) {
        int32_t ret = HI_SUCCESS;
        // Copy valid Y data
        for (uint32_t i = 0; i < frame.height; i++) {
            ret = aclrtMemcpy(yPlane + i * frame.width, frame.width,
                              (uint8_t*)frame.virt_addr[0] + i * outWidthStride,
                              frame.width, ACL_MEMCPY_DEVICE_TO_HOST);
            if (ret != ACL_SUCCESS) {
                delete[] yPlane;
                delete[] uvPlane;
                return;
            }
        }
        // Copy valid UV data
        for (uint32_t i = 0; i < frame.height / 2; i++) {
            ret = aclrtMemcpy(uvPlane + i * frame.width, frame.width,
                              (uint8_t*)frame.virt_addr[0] + i * outWidthStride +
                              outWidthStride * outHeightStride, frame.width,
                              ACL_MEMCPY_DEVICE_TO_HOST);
            if (ret != ACL_SUCCESS) {
                delete[] yPlane;
                delete[] uvPlane;
                return;
            }
        }
    } else {
        // Device mode - copy directly
        for (uint32_t i = 0; i < frame.height; i++) {
            memcpy(yPlane + i * frame.width,
                   (uint8_t*)frame.virt_addr[0] + i * outWidthStride, frame.width);
        }
        for (uint32_t i = 0; i < frame.height / 2; i++) {
            memcpy(uvPlane + i * frame.width,
                   (uint8_t*)frame.virt_addr[0] + i * outWidthStride +
                   outWidthStride * outHeightStride, frame.width);
        }
    }

    FrameData frameData;
    frameData.yPlane = yPlane;
    frameData.uvPlane = uvPlane;
    frameData.width = frame.width;
    frameData.height = frame.height;
    frameData.pts = frame.pts;
    frameData.isValid = true;

    m_frameCallback(std::move(frameData));
}

void VdecCore::Impl::getEveryFrame(uint8_t* inputFileBuf, uint32_t* frameCount,
                                   uint32_t fileSize, hi_payload_type type, uint8_t* dataDev)
{
    int32_t i = 0;
    int32_t usedBytes = 0;
    int32_t readLen = 0;
    uint32_t count = 0;
    uint8_t* bufPointer = nullptr;
    bool isFindStart = false;
    bool isFindEnd = false;

    while (1) {
        isFindStart = false;
        isFindEnd = false;

        bufPointer = inputFileBuf + usedBytes;
        readLen = fileSize - usedBytes;
        if (readLen <= 0) {
            break;
        }

        if (type == HI_PT_H264) {
            for (i = 0; i < readLen - 8; i++) {
                int32_t tmp = bufPointer[i + 3] & 0x1F;
                if ((bufPointer[i] == 0) && (bufPointer[i + 1] == 0) && (bufPointer[i + 2] == 1) &&
                    (((tmp == 0x5 || tmp == 0x1) && ((bufPointer[i + 4] & 0x80) == 0x80)) ||
                    (tmp == 20 && (bufPointer[i + 7] & 0x80) == 0x80))) {
                    isFindStart = true;
                    i += 8;
                    break;
                }
            }

            for (; i < readLen - 8; i++) {
                int32_t tmp = bufPointer[i + 3] & 0x1F;
                if ((bufPointer[i] == 0) && (bufPointer[i + 1] == 0) && (bufPointer[i + 2] == 1) &&
                    ((tmp == 15) || (tmp == 7) || (tmp == 8) || (tmp == 6) ||
                    ((tmp == 5 || tmp == 1) && ((bufPointer[i + 4] & 0x80) == 0x80)) ||
                    (tmp == 20 && (bufPointer[i + 7] & 0x80) == 0x80))) {
                    isFindEnd = true;
                    break;
                }
            }

            if (i > 0) {
                readLen = i;
            }

            if (isFindEnd == false) {
                readLen = i + 8;
            }
        } else if (type == HI_PT_H265) {
            bool isNewPic = false;

            for (i = 0; i < readLen - 6; i++) {
                uint32_t tmp = (bufPointer[i + 3] & 0x7E) >> 1;
                if ((bufPointer[i + 0] == 0) && (bufPointer[i + 1] == 0) && (bufPointer[i + 2] == 1) &&
                    (tmp >= 0 && tmp <= 21) && ((bufPointer[i + 5] & 0x80) == 0x80)) {
                    isNewPic = true;
                }

                if (isNewPic == true) {
                    isFindStart = true;
                    i += 6;
                    break;
                }
            }

            for (; i < readLen - 6; i++) {
                uint32_t tmp = (bufPointer[i + 3] & 0x7E) >> 1;
                isNewPic = ((bufPointer[i + 0] == 0) && (bufPointer[i + 1] == 0) && (bufPointer[i + 2] == 1) &&
                    ((tmp == 32) || (tmp == 33) || (tmp == 34) || (tmp == 39) || (tmp == 40) ||
                    ((tmp >= 0 && tmp <= 21) && (bufPointer[i + 5] & 0x80) == 0x80)));

                if (isNewPic == true) {
                    isFindEnd = true;
                    break;
                }
            }

            if (i > 0) {
                readLen = i;
            }

            if (isFindEnd == false) {
                readLen = i + 6;
            }
        }

        if (m_runMode == ACL_HOST) {
            m_frameAddr[count] = (bufPointer - inputFileBuf) + dataDev;
        } else {
            m_frameAddr[count] = bufPointer;
        }
        m_frameLen[count] = readLen;
        count++;
        usedBytes = usedBytes + readLen;
    }

    *frameCount = count;
}

void VdecCore::Impl::getCurrentTimeUs(uint64_t& timeUs)
{
    struct timeval curTime;
    gettimeofday(&curTime, nullptr);
    timeUs = (uint64_t)curTime.tv_sec * 1000000 + curTime.tv_usec;
}

void VdecCore::Impl::delayExec(uint64_t execTime, int32_t seconds)
{
    struct timeval currentTime;
    uint64_t tmpCurtime = 0;
    uint64_t secondToUs = 1000000;

    gettimeofday(&currentTime, nullptr);
    tmpCurtime = currentTime.tv_sec * secondToUs + currentTime.tv_usec;

    uint64_t nextExecTime = execTime + seconds * secondToUs;

    while (tmpCurtime < nextExecTime) {
        usleep(500);
        gettimeofday(&currentTime, nullptr);
        tmpCurtime = currentTime.tv_sec * secondToUs + currentTime.tv_usec;
    }
}
