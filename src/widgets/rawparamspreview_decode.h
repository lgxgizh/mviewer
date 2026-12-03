#pragma once

// Internal decode path for RawParamsPreviewWidget. Not a public API.
// Uses the request's unsaved parameters. Do not call decodePlainRawFile():
// that resolves through the param store and would ignore dialog edits.

#include "widgets/rawparamspreview.h"

namespace mviewer::ui::previewdecode
{

int frameIndex(const mviewer::core::yuv::Format &format, qint64 fileSize, int anchor);

RawParamsPreviewWidget::TestDecodeResult
decode(const RawParamsPreviewWidget::TestDecodeRequest &request);

} // namespace mviewer::ui::previewdecode
