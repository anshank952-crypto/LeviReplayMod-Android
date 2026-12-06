#include "MediaCodecVideoWriter.h"
#include <android/log.h>
#include <fcntl.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkMediaMuxer.h>
#include <unistd.h>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

struct MediaCodecVideoWriter::Impl {
    AMediaCodec*  codec = nullptr;
    AMediaMuxer*  muxer = nullptr;
    int           fd = -1;
    ssize_t       trackIdx = -1;
    bool          muxerStarted = false;
    VideoExportSettings cfg{};
    std::vector<uint8_t> nv12;
};

static void rgbaToNv12(const uint8_t* rgba, uint32_t w, uint32_t h, std::vector<uint8_t>& nv12) {
    nv12.resize(static_cast<size_t>(w) * h * 3 / 2);
    uint8_t* yPlane  = nv12.data();
    uint8_t* uvPlane = yPlane + static_cast<size_t>(w) * h;

    for (uint32_t y = 0; y < h; ++y) {
        // Flip vertically (OpenGL bottom-left origin -> top-left video)
        const uint8_t* row = rgba + static_cast<size_t>(h - 1 - y) * w * 4;
        for (uint32_t x = 0; x < w; ++x) {
            int r = row[x * 4 + 0], g = row[x * 4 + 1], b = row[x * 4 + 2];
            int Y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
            yPlane[y * w + x] = static_cast<uint8_t>(Y < 0 ? 0 : (Y > 255 ? 255 : Y));
            if ((y & 1) == 0 && (x & 1) == 0) {
                int U = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
                int V = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
                size_t uvIdx = (y / 2) * w + x;
                uvPlane[uvIdx + 0] = static_cast<uint8_t>(U < 0 ? 0 : (U > 255 ? 255 : U));
                uvPlane[uvIdx + 1] = static_cast<uint8_t>(V < 0 ? 0 : (V > 255 ? 255 : V));
            }
        }
    }
}

bool MediaCodecVideoWriter::open(VideoExportSettings const& settings) {
    mImpl = new Impl();
    mImpl->cfg = settings;

    const char* mime = settings.useHevc ? "video/hevc" : "video/avc";
    mImpl->codec = AMediaCodec_createEncoderByType(mime);
    if (!mImpl->codec) return false;

    AMediaFormat* fmt = AMediaFormat_new();
    AMediaFormat_setString(fmt, AMEDIAFORMAT_KEY_MIME, mime);
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, static_cast<int32_t>(settings.width));
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, static_cast<int32_t>(settings.height));
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_BIT_RATE, static_cast<int32_t>(settings.bitrateBps));
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_FRAME_RATE, static_cast<int32_t>(settings.fps));
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, 21); // COLOR_FormatYUV420SemiPlanar (NV12)

    if (AMediaCodec_configure(mImpl->codec, fmt, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK) {
        AMediaFormat_delete(fmt);
        return false;
    }
    AMediaFormat_delete(fmt);

    mImpl->fd = ::open(settings.outputPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (mImpl->fd < 0) return false;

    mImpl->muxer = AMediaMuxer_new(mImpl->fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
    AMediaCodec_start(mImpl->codec);
    LOGI("MediaCodecVideoWriter started: %s (%ux%u @ %ufps)", settings.outputPath.c_str(), settings.width, settings.height, settings.fps);
    return true;
}

bool MediaCodecVideoWriter::writeRgbaFrame(const uint8_t* rgba, uint32_t srcW, uint32_t srcH, uint64_t frameIndex) {
    if (!mImpl || !mImpl->codec) return false;
    rgbaToNv12(rgba, srcW, srcH, mImpl->nv12);

    ssize_t inIdx = AMediaCodec_dequeueInputBuffer(mImpl->codec, 10000);
    if (inIdx >= 0) {
        size_t bufSz = 0;
        uint8_t* dst = AMediaCodec_getInputBuffer(mImpl->codec, static_cast<size_t>(inIdx), &bufSz);
        size_t copySz = std::min(bufSz, mImpl->nv12.size());
        std::memcpy(dst, mImpl->nv12.data(), copySz);
        uint64_t ptsUs = (frameIndex * 1000000ULL) / mImpl->cfg.fps;
        AMediaCodec_queueInputBuffer(mImpl->codec, static_cast<size_t>(inIdx), 0, copySz, ptsUs, 0);
    }

    AMediaCodecBufferInfo info{};
    ssize_t outIdx = AMediaCodec_dequeueOutputBuffer(mImpl->codec, &info, 0);
    while (outIdx >= 0 || outIdx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
        if (outIdx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            AMediaFormat* outFmt = AMediaCodec_getOutputFormat(mImpl->codec);
            mImpl->trackIdx = AMediaMuxer_addTrack(mImpl->muxer, outFmt);
            AMediaFormat_delete(outFmt);
            AMediaMuxer_start(mImpl->muxer);
            mImpl->muxerStarted = true;
        } else {
            size_t outSz = 0;
            uint8_t* outBuf = AMediaCodec_getOutputBuffer(mImpl->codec, static_cast<size_t>(outIdx), &outSz);
            if (mImpl->muxerStarted && info.size > 0) {
                AMediaMuxer_writeSampleData(mImpl->muxer, static_cast<size_t>(mImpl->trackIdx), outBuf, &info);
            }
            AMediaCodec_releaseOutputBuffer(mImpl->codec, static_cast<size_t>(outIdx), false);
        }
        outIdx = AMediaCodec_dequeueOutputBuffer(mImpl->codec, &info, 0);
    }
    return true;
}

void MediaCodecVideoWriter::close() {
    if (!mImpl) return;
    if (mImpl->codec) {
        AMediaCodec_stop(mImpl->codec);
        AMediaCodec_delete(mImpl->codec);
    }
    if (mImpl->muxer) {
        if (mImpl->muxerStarted) AMediaMuxer_stop(mImpl->muxer);
        AMediaMuxer_delete(mImpl->muxer);
    }
    if (mImpl->fd >= 0) ::close(mImpl->fd);
    delete mImpl;
    mImpl = nullptr;
}

} // namespace playback::android
