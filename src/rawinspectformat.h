#pragma once

#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvSampleProbe.h"

#include <QString>

namespace mviewer::ui
{

QString formatRawInspectRoiText(const mviewer::core::rawplain::BayerQuadStats &stats, int x, int y,
                                int w, int h);

QString formatYuvInspectRoiText(const mviewer::core::yuv::YuvRoiStats &stats, int x, int y, int w,
                                int h);

} // namespace mviewer::ui
