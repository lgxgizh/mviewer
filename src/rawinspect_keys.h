#pragma once

// Qt adapter for mapInspectShortcut. The mapping itself stays in core.

#include "core/analysis/RawInspectKeys.h"

#include <Qt>

namespace mviewer
{

inline InspectKey inspectKeyFromQt(int key) noexcept
{
    if (key >= Qt::Key_0 && key <= Qt::Key_7)
    {
        return static_cast<InspectKey>(static_cast<int>(InspectKey::Digit0) + (key - Qt::Key_0));
    }
    if (key == Qt::Key_V)
        return InspectKey::V;
    return InspectKey::Other;
}

inline InspectMods inspectModsFromQt(Qt::KeyboardModifiers modifiers) noexcept
{
    const Qt::KeyboardModifiers mods = modifiers & ~Qt::KeyboardModifier(Qt::KeypadModifier);
    const bool alt = mods.testFlag(Qt::AltModifier);
    const bool shift = mods.testFlag(Qt::ShiftModifier);
    const bool ctrl = mods.testFlag(Qt::ControlModifier);
    if (!alt && !shift && !ctrl)
        return InspectMods::None;
    if (alt && !shift && !ctrl)
        return InspectMods::Alt;
    if (shift && !alt && !ctrl)
        return InspectMods::Shift;
    if (ctrl && !alt && !shift)
        return InspectMods::Ctrl;
    if (ctrl && alt && !shift)
        return InspectMods::CtrlAlt;
    return InspectMods::Other;
}

inline InspectAction mapInspectShortcutQt(PixelGridInspectKind kind, int key,
                                          Qt::KeyboardModifiers modifiers) noexcept
{
    return mapInspectShortcut(kind, inspectKeyFromQt(key), inspectModsFromQt(modifiers));
}

} // namespace mviewer
