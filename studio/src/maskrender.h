#pragma once
#include <QColor>
#include <QImage>

// Radius is in mask pixels. The returned alpha never exceeds the original selection.
QImage softenMask(const QImage &mask, int radius);
QImage colorPreview(const QImage &photo, const QImage &mask, QColor target);
