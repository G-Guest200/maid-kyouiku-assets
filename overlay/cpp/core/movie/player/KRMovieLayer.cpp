#include "KRMovieLayer.h"
#include "VideoCodec.h"
#include "LayerBitmapIntf.h"
#include "Application.h"
#include "VideoOvlImpl.h"

#include <algorithm>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

extern "C" {
#include "libswscale/swscale.h"
}

NS_KRMOVIE_BEGIN

namespace {
#if defined(__aarch64__)
    // Exact BT.601 studio-range YUV420P -> RGBA8888 NEON kernel (8 pixels x 2 rows).
    // Uses 32-bit accumulation so it is bit-exact to (298*C + chroma + 128) >> 8
    // with zero 16-bit overflow risk.
    void ConvertYuv420pToRgbaNeon(const uint8_t *yPlane, int yStride,
                                  const uint8_t *uPlane, int uStride,
                                  const uint8_t *vPlane, int vStride,
                                  uint8_t *rgba, int rgbaStride, int width,
                                  int height) {
        const uint8x8_t c16 = vdup_n_u8(16);
        const int16x8_t c128_16 = vdupq_n_s16(128);
        const int32x4_t c128_32 = vdupq_n_s32(128);
        const int16x4_t k298 = vdup_n_s16(298);
        const int16x4_t k409 = vdup_n_s16(409);
        const int16x4_t k100 = vdup_n_s16(100);
        const int16x4_t k208 = vdup_n_s16(208);
        const int16x4_t k516 = vdup_n_s16(516);
        const uint8x8_t alpha = vdup_n_u8(255);

        auto packChannel = [](int32x4_t lo, int32x4_t hi) -> uint8x8_t {
            const uint16x4_t uLo = vqshrun_n_s32(lo, 8);
            const uint16x4_t uHi = vqshrun_n_s32(hi, 8);
            return vqmovn_u16(vcombine_u16(uLo, uHi));
        };

        auto convertRow = [&](const uint8_t *yRow, uint8_t *dstRow,
                              int32x4_t rLo, int32x4_t rHi, int32x4_t gLo,
                              int32x4_t gHi, int32x4_t bLo, int32x4_t bHi) {
            const uint8x8_t y8 = vqsub_u8(vld1_u8(yRow), c16);
            const int16x8_t y16 = vreinterpretq_s16_u16(vmovl_u8(y8));
            const int32x4_t yLo = vmull_s16(vget_low_s16(y16), k298);
            const int32x4_t yHi = vmull_s16(vget_high_s16(y16), k298);

            uint8x8x4_t out;
            out.val[0] = packChannel(vaddq_s32(yLo, rLo), vaddq_s32(yHi, rHi));
            out.val[1] = packChannel(vaddq_s32(yLo, gLo), vaddq_s32(yHi, gHi));
            out.val[2] = packChannel(vaddq_s32(yLo, bLo), vaddq_s32(yHi, bHi));
            out.val[3] = alpha;
            vst4_u8(dstRow, out);
        };

        const int simdWidth = width & ~7;
        for(int y = 0; y < height; y += 2) {
            const uint8_t *yRow0 = yPlane + static_cast<ptrdiff_t>(y) * yStride;
            const uint8_t *yRow1 = yRow0 + yStride;
            const uint8_t *uRow =
                uPlane + static_cast<ptrdiff_t>(y >> 1) * uStride;
            const uint8_t *vRow =
                vPlane + static_cast<ptrdiff_t>(y >> 1) * vStride;
            uint8_t *dstRow0 = rgba + static_cast<ptrdiff_t>(y) * rgbaStride;
            uint8_t *dstRow1 = dstRow0 + rgbaStride;

            int x = 0;
            for(; x < simdWidth; x += 8) {
                uint32_t u4 = 0, v4 = 0;
                std::memcpy(&u4, uRow + (x >> 1), sizeof(u4));
                std::memcpy(&v4, vRow + (x >> 1), sizeof(v4));
                const uint8x8_t uPair = vreinterpret_u8_u32(vdup_n_u32(u4));
                const uint8x8_t vPair = vreinterpret_u8_u32(vdup_n_u32(v4));
                const uint8x8_t uDup = vzip1_u8(uPair, uPair);
                const uint8x8_t vDup = vzip1_u8(vPair, vPair);

                const int16x8_t d = vsubq_s16(
                    vreinterpretq_s16_u16(vmovl_u8(uDup)), c128_16);
                const int16x8_t e = vsubq_s16(
                    vreinterpretq_s16_u16(vmovl_u8(vDup)), c128_16);
                const int16x4_t dLo = vget_low_s16(d);
                const int16x4_t dHi = vget_high_s16(d);
                const int16x4_t eLo = vget_low_s16(e);
                const int16x4_t eHi = vget_high_s16(e);

                const int32x4_t rLo = vmlal_s16(c128_32, eLo, k409);
                const int32x4_t rHi = vmlal_s16(c128_32, eHi, k409);
                const int32x4_t gLo =
                    vmlsl_s16(vmlsl_s16(c128_32, dLo, k100), eLo, k208);
                const int32x4_t gHi =
                    vmlsl_s16(vmlsl_s16(c128_32, dHi, k100), eHi, k208);
                const int32x4_t bLo = vmlal_s16(c128_32, dLo, k516);
                const int32x4_t bHi = vmlal_s16(c128_32, dHi, k516);

                convertRow(yRow0 + x, dstRow0 + x * 4, rLo, rHi, gLo, gHi, bLo,
                           bHi);
                convertRow(yRow1 + x, dstRow1 + x * 4, rLo, rHi, gLo, gHi, bLo,
                           bHi);
            }
            for(; x < width; ++x) {
                const int d = static_cast<int>(uRow[x >> 1]) - 128;
                const int e = static_cast<int>(vRow[x >> 1]) - 128;
                const int rc = 409 * e + 128;
                const int gc = -100 * d - 208 * e + 128;
                const int bc = 516 * d + 128;
                auto store = [&](const uint8_t *yr, uint8_t *dr) {
                    const int c = std::max(0, static_cast<int>(yr[x]) - 16);
                    const int yv = 298 * c;
                    dr[x * 4 + 0] =
                        static_cast<uint8_t>(std::clamp((yv + rc) >> 8, 0, 255));
                    dr[x * 4 + 1] =
                        static_cast<uint8_t>(std::clamp((yv + gc) >> 8, 0, 255));
                    dr[x * 4 + 2] =
                        static_cast<uint8_t>(std::clamp((yv + bc) >> 8, 0, 255));
                    dr[x * 4 + 3] = 255;
                };
                store(yRow0, dstRow0);
                store(yRow1, dstRow1);
            }
        }
    }
#endif
} // namespace

VideoPresentLayer::~VideoPresentLayer() {
    TVPRemoveContinuousEventHook(this);
    std::lock_guard<std::mutex> lk(m_mtxPicture);
    for(int i = 0; i < m_freeBufferCount; ++i) {
        if(m_freeBuffers[i]) {
            TJSAlignedDealloc(m_freeBuffers[i]);
            m_freeBuffers[i] = nullptr;
        }
    }
    m_freeBufferCount = 0;
    m_freeBufferBytes = 0;
}

tTVPBaseTexture *VideoPresentLayer::GetFrontBuffer() {
    BitmapPicture pic;
    if(!m_usedPicture) {
        return nullptr;
    }
    {
        std::lock_guard<std::mutex> lk(m_mtxPicture);
        BitmapPicture &picbuf = m_picture[m_curPicture];
        picbuf.swap(pic);
        m_curPicture = (m_curPicture + 1) & (MAX_BUFFER_COUNT - 1);
        --m_usedPicture;
        assert(m_usedPicture >= 0);
        m_condPicture.notify_all();
    }
    FrameMove();
    int n = m_nCurBmpBuff;
    m_nCurBmpBuff = !m_nCurBmpBuff;
    m_BmpBits[n]->Update(pic.data[0], pic.width * 4, 0, 0, pic.width,
                         pic.height);
    // Recycle the RGBA buffer back to AddVideoPicture to avoid per-frame
    // 8MB mmap/munmap churn.
    if(pic.data[0] && pic.width > 0 && pic.height > 0) {
        const size_t bytes =
            static_cast<size_t>(pic.width) * static_cast<size_t>(pic.height) * 4;
        std::lock_guard<std::mutex> lk(m_mtxPicture);
        if(bytes == m_freeBufferBytes && m_freeBufferCount < MAX_BUFFER_COUNT) {
            m_freeBuffers[m_freeBufferCount++] = pic.data[0];
            pic.data[0] = nullptr;
        }
    }
    return m_BmpBits[n];
}

void VideoPresentLayer::SetVideoBuffer(tTVPBaseTexture *buff1,
                                       tTVPBaseTexture *buff2, long size) {
    m_BmpBits[0] = buff1;
    m_BmpBits[1] = buff2;
    m_nCurBmpBuff = 0;
    //	TVPAddContinuousEventHook(this);
}

void VideoPresentLayer::OnContinuousCallback(tjs_uint64 tick) {
    if(!m_usedPicture)
        return;
    double m_curpts = m_pPlayer->GetClock() / DVD_TIME_BASE;
    {
        std::lock_guard<std::mutex> lk(m_mtxPicture);
        BitmapPicture &picbuf = m_picture[m_curPicture];
        // check pts
        if(picbuf.pts > m_curpts) { // present in future
            return;
        }
    }
#if 0
        do { // skip frame
            pic.Clear();
            picbuf.swap(pic);
            m_curPicture = (m_curPicture + 1) & (MAX_BUFFER_COUNT - 1);
            --m_usedPicture;
        } while (m_usedPicture > 0 && m_curpts >= m_picture[m_curPicture].pts);
        assert(m_usedPicture >= 0);
#endif
    OnPlayEvent(KRMovieEvent::Update, nullptr);
}

int VideoPresentLayer::AddVideoPicture(DVDVideoPicture &pic, int index) {
    // from other thread
    if(pic.format != RENDER_FMT_YUV420P)
        return -2;
    if(pic.pts == DVD_NOPTS_VALUE)
        return 0;

    if(m_usedPicture >= MAX_BUFFER_COUNT) {
        std::unique_lock<std::mutex> lk(m_mtxPicture);
        m_condPicture.wait(lk);
    }
    if(m_usedPicture >= MAX_BUFFER_COUNT)
        return -1;

    int width = pic.iWidth, height = pic.iHeight;
    const size_t bytes =
        static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    uint8_t *data = nullptr;
    {
        std::lock_guard<std::mutex> lk(m_mtxPicture);
        if(m_freeBufferBytes != bytes) {
            for(int i = 0; i < m_freeBufferCount; ++i) {
                if(m_freeBuffers[i]) {
                    TJSAlignedDealloc(m_freeBuffers[i]);
                    m_freeBuffers[i] = nullptr;
                }
            }
            m_freeBufferCount = 0;
            m_freeBufferBytes = bytes;
        }
        if(m_freeBufferCount > 0) {
            data = m_freeBuffers[--m_freeBufferCount];
            m_freeBuffers[m_freeBufferCount] = nullptr;
        }
    }
    if(!data)
        data = (uint8_t *)TJSAlignedAlloc(bytes, 4);
    int datasize = width * 4;

#if defined(__aarch64__)
    if(width >= 16 && (height & 1) == 0 && pic.data[0] && pic.data[1] &&
       pic.data[2]) {
        ConvertYuv420pToRgbaNeon(pic.data[0], pic.iLineSize[0], pic.data[1],
                                 pic.iLineSize[1], pic.data[2],
                                 pic.iLineSize[2], data, datasize, width,
                                 height);
    } else
#endif
    {
        img_convert_ctx = sws_getCachedContext(
            img_convert_ctx, width, height, AV_PIX_FMT_YUV420P, width, height,
            AV_PIX_FMT_RGBA, /*sws_flags*/ SWS_FAST_BILINEAR, nullptr, nullptr,
            nullptr);
        assert(img_convert_ctx);
        sws_scale(img_convert_ctx, pic.data, pic.iLineSize, 0, pic.iHeight,
                  &data, &datasize);
    }

    {
        std::lock_guard<std::mutex> lk(m_mtxPicture);
        BitmapPicture &picbuf =
            m_picture[(m_curPicture + m_usedPicture) & (MAX_BUFFER_COUNT - 1)];
        picbuf.Clear();
        picbuf.width = width;
        picbuf.height = height;
        picbuf.data[0] = data;
        picbuf.pts = pic.pts / DVD_TIME_BASE;
        ++m_usedPicture;
    }

    return MAX_BUFFER_COUNT - m_usedPicture;
}

void MoviePlayerLayer::BuildGraph(tTJSNI_VideoOverlay *callbackwin,
                                  IStream *stream, const tjs_char *streamname,
                                  const tjs_char *type, uint64_t size) {
    m_pCallbackWin = callbackwin;
    m_pPlayer->SetCallback([this](auto &&PH1, auto &&PH2) {
        OnPlayEvent(std::forward<decltype(PH1)>(PH1),
                    std::forward<decltype(PH2)>(PH2));
    });
    m_pPlayer->OpenFromStream(stream, streamname, type, size);
}

void MoviePlayerLayer::OnPlayEvent(KRMovieEvent msg, void *p) {
    if(msg == KRMovieEvent::Update) {
        NativeEvent ev(WM_GRAPHNOTIFY);
        ev.WParam = EC_UPDATE;
        int frame;
        GetFrame(&frame);
        ev.LParam = frame;
        m_pCallbackWin->WndProc(ev); // in the same thread
    } else if(msg == KRMovieEvent::Ended) {
        NativeEvent ev(WM_GRAPHNOTIFY);
        ev.WParam = EC_COMPLETE;
        ev.LParam = 0;
        m_pCallbackWin->PostEvent(ev);
    }
}

void MoviePlayerLayer::Play() {
    inherit::Play();
    TVPAddContinuousEventHook(this);
}

NS_KRMOVIE_END
