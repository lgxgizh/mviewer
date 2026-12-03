#include "widgets/rawparamspreview_decode.h"

#include "core/image/QtConvert.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/rawplain/PlainRawRender.h"
#include "core/image/rawplain/PlainRawStride.h"
#include "core/image/yuv/YuvFile.h"
#include "core/image/yuv/YuvSource.h"

#include <QCoreApplication>
#include <QFileInfo>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace mviewer::ui::previewdecode
{

namespace rawplain = mviewer::core::rawplain;
namespace yuv = mviewer::core::yuv;

namespace
{

constexpr int kPreviewEdge = RawParamsPreviewWidget::kPreviewEdge;
constexpr int kPreviewPaneHeight = RawParamsPreviewWidget::kPreviewPaneHeight;

using Result = RawParamsPreviewWidget::TestDecodeResult;
using Request = RawParamsPreviewWidget::TestDecodeRequest;

QString previewText(const char *text)
{
    return QCoreApplication::translate("RawParamsPreviewWidget", text);
}

Result failedResult(const QString &why)
{
    Result result;
    result.error = why.isEmpty() ? previewText("Preview unavailable") : why;
    return result;
}

Result failedResult(const std::string &why)
{
    return failedResult(why.empty() ? QString() : QString::fromStdString(why));
}

Result imageResult(QImage image)
{
    if (image.isNull())
    {
        return failedResult(QString());
    }
    Result result;
    result.image = std::move(image);
    return result;
}

QImage imageFromData(const ImageData &image, std::string &why)
{
    if (image.isNull())
    {
        why = "render failed";
        return {};
    }
    why.clear();
    return mvcore::toQImageFast(image).copy();
}

QImage cropCenter(const QImage &src, int maxW, int maxH)
{
    if (src.isNull() || maxW < 1 || maxH < 1)
    {
        return src;
    }
    const int w = (std::min)(src.width(), maxW);
    const int h = (std::min)(src.height(), maxH);
    if (w == src.width() && h == src.height())
    {
        return src;
    }
    const int x = (src.width() - w) / 2;
    const int y = (src.height() - h) / 2;
    return src.copy(x, y, w, h);
}

bool addNonNeg(int64_t a, int64_t b, int64_t &out)
{
    if (a < 0 || b < 0 || a > std::numeric_limits<int64_t>::max() - b)
    {
        return false;
    }
    out = a + b;
    return true;
}

bool mulNonNeg(int64_t a, int64_t b, int64_t &out)
{
    if (a < 0 || b < 0)
    {
        return false;
    }
    if (a != 0 && b > std::numeric_limits<int64_t>::max() / a)
    {
        return false;
    }
    out = a * b;
    return true;
}

int packingAlign(rawplain::Packing packing)
{
    switch (packing)
    {
    case rawplain::Packing::Mipi10:
        return 4;
    case rawplain::Packing::Mipi12:
        return 2;
    case rawplain::Packing::Bits1:
        return 8;
    case rawplain::Packing::Bits8:
    case rawplain::Packing::Lsb16:
    case rawplain::Packing::Msb16:
        return 1;
    }
    return 1;
}

int snapDown(int value, int align)
{
    if (value <= 0 || align <= 1)
    {
        return value < 0 ? 0 : value;
    }
    return value - (value % align);
}

struct AxisWindow
{
    int origin = 0;
    int length = 0;
};

AxisWindow centeredWindow(int full, int limit, int align, bool even)
{
    AxisWindow axis;
    if (full < 1)
    {
        return axis;
    }
    int length = full < limit ? full : limit;
    if (length < 1)
    {
        length = 1;
    }
    int origin = full > length ? (full - length) / 2 : 0;
    if (even && origin > 0)
    {
        origin &= ~1;
    }
    origin = snapDown(origin, align);
    if (origin >= full)
    {
        origin = 0;
    }
    if (origin + length > full)
    {
        length = full - origin;
    }
    axis.origin = origin;
    axis.length = length;
    return axis;
}

int64_t columnBytes(const rawplain::Params &params, int x)
{
    if (x <= 0)
    {
        return 0;
    }
    switch (params.packing)
    {
    case rawplain::Packing::Bits8:
        return x;
    case rawplain::Packing::Lsb16:
    case rawplain::Packing::Msb16:
        return static_cast<int64_t>(x) * 2;
    case rawplain::Packing::Mipi10:
        return static_cast<int64_t>(x / 4) * 5;
    case rawplain::Packing::Mipi12:
        return static_cast<int64_t>(x / 2) * 3;
    case rawplain::Packing::Bits1:
        return x / 8;
    }
    return 0;
}

bool frameFits(const rawplain::Params &params, int64_t fileSize)
{
    if (fileSize < 0 || !rawplain::isValid(params, nullptr))
    {
        return false;
    }
    const int64_t frame = rawplain::frameBytes(params);
    return frame >= 0 && fileSize >= frame;
}

bool makeColumnWindow(const rawplain::Params &src, int x0, int y0, int width, int height,
                      int64_t fileSize, rawplain::Params &out)
{
    if (width < 1 || height < 1 || x0 < 0 || y0 < 0)
    {
        return false;
    }
    const int64_t stride = rawplain::effectiveRowStride(src);
    int64_t yBytes = 0;
    int64_t delta = 0;
    if (stride < 1 || !mulNonNeg(stride, y0, yBytes) ||
        !addNonNeg(yBytes, columnBytes(src, x0), delta))
    {
        return false;
    }
    rawplain::Params win = src;
    if (win.rowStride <= 0)
    {
        win.rowStride = stride;
    }
    win.width = width;
    win.height = height;
    int64_t header = 0;
    if (!addNonNeg(win.headerOffset, delta, header) || header < 0)
    {
        return false;
    }
    win.headerOffset = header;
    if (!frameFits(win, fileSize))
    {
        return false;
    }
    out = win;
    return true;
}

QImage renderWindow(const std::string &path, const rawplain::Params &params, int64_t fileSize,
                    int maxEdge, std::string &why)
{
    rawplain::PlainRawFileInfo info;
    info.fileSize = fileSize;
    info.resolved.params = params;
    info.resolved.known = true;
    info.resolved.check = rawplain::checkFileSize(params, fileSize);
    std::vector<std::uint16_t> samples;
    if (!rawplain::readPlainRawSamples(path, info, samples, &why))
    {
        return {};
    }
    const ImageData image = rawplain::renderPlainRaw(info.resolved.params, samples, maxEdge);
    return imageFromData(image, why);
}

bool resolvePreview(const Request &req, rawplain::PlainRawFileInfo &info, std::string &why)
{
    info = rawplain::PlainRawFileInfo{};
    info.fileSize = static_cast<int64_t>(req.fileSize);
    const std::string fileName = QFileInfo(req.path).fileName().toUtf8().toStdString();
    info.resolved = rawplain::resolveForFile(req.rawParams, fileName, info.fileSize, req.dumpKind);
    if (!info.resolved.known)
    {
        why = info.resolved.why.empty() ? std::string("invalid parameters") : info.resolved.why;
        return false;
    }
    why.clear();
    return true;
}

Result decodeRawFit(const std::string &path, const rawplain::PlainRawFileInfo &info)
{
    ImageData image;
    std::string why;
    const auto status = rawplain::decodePlainRawStrided(path, info, kPreviewEdge, image, why);
    if (status == rawplain::StridePreviewStatus::Failed)
    {
        return failedResult(why);
    }
    if (status == rawplain::StridePreviewStatus::Ready)
    {
        QImage converted = imageFromData(image, why);
        return converted.isNull() ? failedResult(why) : imageResult(std::move(converted));
    }
    QImage converted = renderWindow(path, info.resolved.params, info.fileSize, kPreviewEdge, why);
    return converted.isNull() ? failedResult(why) : imageResult(std::move(converted));
}

Result decodeRawOneToOne(const std::string &path, const rawplain::Params &src, int64_t fileSize)
{
    const bool bayer = src.cfa != rawplain::Cfa::Mono;
    const AxisWindow xAxis =
        centeredWindow(src.width, kPreviewEdge, packingAlign(src.packing), bayer);
    const AxisWindow yAxis = centeredWindow(src.height, kPreviewPaneHeight, 1, bayer);
    if (xAxis.length < 1 || yAxis.length < 1)
    {
        return failedResult(std::string("invalid parameters"));
    }
    rawplain::Params window;
    bool crop = false;
    if (!makeColumnWindow(src, xAxis.origin, yAxis.origin, xAxis.length, yAxis.length, fileSize,
                          window))
    {
        crop = true;
        if (!makeColumnWindow(src, 0, yAxis.origin, src.width, yAxis.length, fileSize, window))
        {
            return failedResult(std::string("frame is larger than the file"));
        }
    }
    std::string why;
    QImage image = renderWindow(path, window, fileSize, 0, why);
    if (image.isNull())
    {
        return failedResult(why);
    }
    if (crop)
    {
        image = cropCenter(image, kPreviewEdge, kPreviewPaneHeight);
    }
    return imageResult(std::move(image));
}

Result decodeRaw(const Request &req)
{
    rawplain::PlainRawFileInfo info;
    std::string why;
    if (!resolvePreview(req, info, why))
    {
        return failedResult(why);
    }
    const std::string path = req.path.toUtf8().toStdString();
    if (req.viewMode == RawParamsPreviewWidget::ViewMode::OneToOneCenter)
    {
        return decodeRawOneToOne(path, info.resolved.params, info.fileSize);
    }
    return decodeRawFit(path, info);
}

Result decodeYuv(const Request &req)
{
    std::string why;
    const auto layout = yuv::computeFrameLayout(req.yuvFormat, &why);
    if (!layout)
    {
        return failedResult(why);
    }
    const auto count =
        yuv::computeFrameCount(static_cast<int64_t>(req.fileSize), 0, 0, layout->frameBytes);
    if (count.frames < 1)
    {
        return failedResult(previewText("The file is smaller than one frame."));
    }
    yuv::YuvSourceInfo info;
    info.known = true;
    info.format = req.yuvFormat;
    info.frameBytes = layout->frameBytes;
    info.frameCount = count.frames;
    info.trailingBytes = count.trailingBytes;
    int64_t index = req.frameIndex;
    if (index < 0 || index >= count.frames)
    {
        index = 0;
    }
    const auto read = yuv::openYuvReader(req.path.toUtf8().toStdString());
    if (!read)
    {
        return failedResult(previewText("Cannot open the file."));
    }
    const int maxEdge =
        req.viewMode == RawParamsPreviewWidget::ViewMode::OneToOneCenter ? 0 : kPreviewEdge;
    const ImageData image = yuv::readYuvFrameImage(info, index, read, maxEdge, req.chroma, &why);
    QImage converted = imageFromData(image, why);
    if (converted.isNull())
    {
        return failedResult(why);
    }
    if (req.viewMode == RawParamsPreviewWidget::ViewMode::OneToOneCenter)
    {
        converted = cropCenter(converted, kPreviewEdge, kPreviewPaneHeight);
    }
    return imageResult(std::move(converted));
}

} // namespace

int frameIndex(const yuv::Format &format, qint64 fileSize, int anchor)
{
    const auto layout = yuv::computeFrameLayout(format);
    if (!layout || layout->frameBytes <= 0 || fileSize <= 0)
    {
        return 0;
    }
    const auto count =
        yuv::computeFrameCount(static_cast<int64_t>(fileSize), 0, 0, layout->frameBytes);
    if (count.frames <= 0)
    {
        return 0;
    }
    int64_t index = 0;
    if (anchor == 1)
    {
        index = count.frames / 2;
    }
    else if (anchor >= 2)
    {
        index = count.frames - 1;
    }
    if (index < 0)
    {
        index = 0;
    }
    if (index >= count.frames)
    {
        index = count.frames - 1;
    }
    return static_cast<int>(index);
}

Result decode(const Request &request)
{
    if (request.kind == RawParamsPreviewWidget::Kind::PlainRaw)
    {
        return decodeRaw(request);
    }
    return decodeYuv(request);
}

} // namespace mviewer::ui::previewdecode
