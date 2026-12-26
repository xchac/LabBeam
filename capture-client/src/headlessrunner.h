#pragma once

#include "capturetypes.h"

#include <QString>

namespace labbeam {

struct HeadlessOptions {
    QRect region;
    int fps = 30;
    int durationSeconds = 10;
    QString outputUrl; // local .flv path or rtmp(s):// URL
    int outputWidth = 1280;
    int outputHeight = 720;
    int bitrateKbps = 2500;
    bool audioEnabled = true;
};

// Runs screen capture -> H.264 -> FLV without creating any window. Used for
// background/automated acceptance, where it must not steal desktop focus.
// Returns 0 on success, non-zero on configuration/runtime failure.
int runHeadless(const HeadlessOptions& options);

} // namespace labbeam
