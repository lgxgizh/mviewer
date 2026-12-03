#include "core/analysis/PixelGridSample.h"

#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/yuv/YuvFile.h"

namespace mviewer
{

PixelGridInspectKind pixelGridInspectKind(const std::string &path)
{
    try
    {
        if (mviewer::core::rawplain::isPlainRawPath(path))
            return PixelGridInspectKind::PlainRaw;
        if (mviewer::core::yuv::isYuvPath(path))
            return PixelGridInspectKind::Yuv;
        return PixelGridInspectKind::None;
    }
    catch (...)
    {
        return PixelGridInspectKind::None;
    }
}

PixelGridFetchedPatch fetchPixelGridPatchWith(const std::string &path, std::int64_t frameIndex,
                                              int x, int y, int width, int height,
                                              const PixelGridRawFetch &rawFetch,
                                              const PixelGridYuvFetch &yuvFetch)
{
    PixelGridFetchedPatch fetched;
    try
    {
        fetched.kind = pixelGridInspectKind(path);
        if (fetched.kind == PixelGridInspectKind::PlainRaw)
        {
            if (rawFetch)
                fetched.raw = rawFetch(path, x, y, width, height);
            return fetched;
        }
        if (fetched.kind == PixelGridInspectKind::Yuv)
        {
            if (yuvFetch)
                fetched.yuv = yuvFetch(path, frameIndex, x, y, width, height);
        }
        return fetched;
    }
    catch (...)
    {
        return {};
    }
}

PixelGridFetchedPatch fetchPixelGridPatch(const std::string &path, std::int64_t frameIndex, int x,
                                          int y, int width, int height)
{
    // Kind is decided before either probe is named, so a JPEG/PNG path does not
    // build a std::function or touch the RAW/YUV caches.
    PixelGridFetchedPatch fetched;
    try
    {
        fetched.kind = pixelGridInspectKind(path);
        if (fetched.kind == PixelGridInspectKind::PlainRaw)
        {
            fetched.raw = mviewer::core::rawplain::samplePlainRawRect(
                path, x, y, width, height, mviewer::core::rawplain::SampleRead::CachedOrAsync);
            return fetched;
        }
        if (fetched.kind == PixelGridInspectKind::Yuv)
        {
            fetched.yuv = mviewer::core::yuv::readCachedYuvRect(
                path, frameIndex, x, y, width, height,
                mviewer::core::yuv::SampleRead::CachedOrAsync);
        }
        return fetched;
    }
    catch (...)
    {
        return {};
    }
}

} // namespace mviewer
