#pragma once

#include "core/analysis/PixelGridSample.h"
#include "core/image/yuv/YuvPlaneRender.h"

#include <cstdint>

// Qt-free Alt / V mapping for plain RAW and YUV inspect. Shift+0..6 stays
// OverlayMode. Ctrl+Alt+V stays Flip Vertical. JPEG/PNG (kind None) is a no-op.

namespace mviewer
{

enum class InspectKey : std::uint8_t
{
    Other = 0,
    Digit0 = 1,
    Digit1,
    Digit2,
    Digit3,
    Digit4,
    Digit5,
    Digit6,
    Digit7,
    V
};

enum class InspectMods : std::uint8_t
{
    None = 0,
    Alt,
    Shift,
    Ctrl,
    CtrlAlt,
    Other
};

enum class InspectActionKind : std::uint8_t
{
    None = 0,
    SetRawMode,
    SetYuvMode,
    TogglePixelValues
};

struct InspectAction
{
    InspectActionKind kind = InspectActionKind::None;
    mviewer::core::rawplain::RawViewMode rawMode =
        mviewer::core::rawplain::RawViewMode::DemosaicRgb;
    mviewer::core::yuv::YuvViewMode yuvMode = mviewer::core::yuv::YuvViewMode::Rgb;
};

inline InspectAction mapRawInspectDigit(InspectKey key) noexcept
{
    using mviewer::core::rawplain::RawViewMode;
    InspectAction action;
    action.kind = InspectActionKind::SetRawMode;
    switch (key)
    {
    case InspectKey::Digit0:
        action.rawMode = RawViewMode::DemosaicRgb;
        break;
    case InspectKey::Digit1:
        action.rawMode = RawViewMode::RawMosaicGray;
        break;
    case InspectKey::Digit2:
        action.rawMode = RawViewMode::PlaneR;
        break;
    case InspectKey::Digit3:
        action.rawMode = RawViewMode::PlaneGr;
        break;
    case InspectKey::Digit4:
        action.rawMode = RawViewMode::PlaneGb;
        break;
    case InspectKey::Digit5:
        action.rawMode = RawViewMode::PlaneB;
        break;
    case InspectKey::Digit6:
        action.rawMode = RawViewMode::GrGbDiff;
        break;
    case InspectKey::Digit7:
        action.rawMode = RawViewMode::SplitQuad;
        break;
    default:
        action.kind = InspectActionKind::None;
        break;
    }
    return action;
}

inline InspectAction mapYuvInspectDigit(InspectKey key) noexcept
{
    using mviewer::core::yuv::YuvViewMode;
    InspectAction action;
    action.kind = InspectActionKind::SetYuvMode;
    switch (key)
    {
    case InspectKey::Digit0:
        action.yuvMode = YuvViewMode::Rgb;
        break;
    case InspectKey::Digit1:
        action.yuvMode = YuvViewMode::PlaneY;
        break;
    case InspectKey::Digit2:
        action.yuvMode = YuvViewMode::PlaneU;
        break;
    case InspectKey::Digit3:
        action.yuvMode = YuvViewMode::PlaneV;
        break;
    case InspectKey::Digit4:
        action.yuvMode = YuvViewMode::ChromaUV;
        break;
    case InspectKey::Digit5:
        action.yuvMode = YuvViewMode::SplitYuv;
        break;
    default:
        action.kind = InspectActionKind::None;
        break;
    }
    return action;
}

// Bare V toggles pixel values. Alt+digit selects a plane. Any other modifier,
// including Shift and Ctrl+Alt, is ignored so existing shortcuts keep the key.
inline InspectAction mapInspectShortcut(PixelGridInspectKind kind, InspectKey key,
                                        InspectMods mods) noexcept
{
    if (kind != PixelGridInspectKind::PlainRaw && kind != PixelGridInspectKind::Yuv)
        return {};
    if (mods == InspectMods::None && key == InspectKey::V)
    {
        InspectAction toggle;
        toggle.kind = InspectActionKind::TogglePixelValues;
        return toggle;
    }
    if (mods != InspectMods::Alt)
        return {};
    if (kind == PixelGridInspectKind::PlainRaw)
        return mapRawInspectDigit(key);
    return mapYuvInspectDigit(key);
}

} // namespace mviewer
