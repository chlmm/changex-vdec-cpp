#ifndef FRAME_DATA_H
#define FRAME_DATA_H

#include <cstdint>
#include <algorithm>

struct FrameData {
    uint8_t* yPlane = nullptr;
    uint8_t* uvPlane = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t pts = 0;
    bool isValid = false;

    // Default constructor
    FrameData() = default;

    ~FrameData() {
        delete[] yPlane;
        delete[] uvPlane;
    }

    // Copy constructor (required for Qt meta-type system)
    FrameData(const FrameData& other)
        : width(other.width)
        , height(other.height)
        , pts(other.pts)
        , isValid(other.isValid)
    {
        if (other.yPlane && width > 0 && height > 0) {
            size_t ySize = width * height;
            yPlane = new uint8_t[ySize];
            std::copy(other.yPlane, other.yPlane + ySize, yPlane);
        }
        if (other.uvPlane && width > 0 && height > 0) {
            size_t uvSize = width * height / 2;
            uvPlane = new uint8_t[uvSize];
            std::copy(other.uvPlane, other.uvPlane + uvSize, uvPlane);
        }
    }

    // Copy assignment operator (required for Qt meta-type system)
    FrameData& operator=(const FrameData& other) {
        if (this != &other) {
            delete[] yPlane;
            delete[] uvPlane;

            width = other.width;
            height = other.height;
            pts = other.pts;
            isValid = other.isValid;

            if (other.yPlane && width > 0 && height > 0) {
                size_t ySize = width * height;
                yPlane = new uint8_t[ySize];
                std::copy(other.yPlane, other.yPlane + ySize, yPlane);
            }
            if (other.uvPlane && width > 0 && height > 0) {
                size_t uvSize = width * height / 2;
                uvPlane = new uint8_t[uvSize];
                std::copy(other.uvPlane, other.uvPlane + uvSize, uvPlane);
            }
        }
        return *this;
    }

    // Move constructor
    FrameData(FrameData&& other) noexcept
        : yPlane(other.yPlane)
        , uvPlane(other.uvPlane)
        , width(other.width)
        , height(other.height)
        , pts(other.pts)
        , isValid(other.isValid)
    {
        other.yPlane = nullptr;
        other.uvPlane = nullptr;
        other.isValid = false;
    }

    // Move assignment operator
    FrameData& operator=(FrameData&& other) noexcept {
        if (this != &other) {
            delete[] yPlane;
            delete[] uvPlane;
            yPlane = other.yPlane;
            uvPlane = other.uvPlane;
            width = other.width;
            height = other.height;
            pts = other.pts;
            isValid = other.isValid;
            other.yPlane = nullptr;
            other.uvPlane = nullptr;
            other.isValid = false;
        }
        return *this;
    }
};

#endif // FRAME_DATA_H
