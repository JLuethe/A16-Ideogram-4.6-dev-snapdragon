#include "maskrender.h"
#include <QVector>
#include <array>
#include <cmath>

QImage softenMask(const QImage &mask, int radius) {
    if (radius <= 0 || mask.isNull())
        return mask;
    // Summed-area table makes the box average constant time per pixel.
    const int w = mask.width(), h = mask.height(), stride = w + 1;
    QVector<quint32> sum(stride * (h + 1), 0);
    for (int y = 0; y < h; y++) {
        quint32 row = 0;
        auto *line = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
        for (int x = 0; x < w; x++) {
            row += qAlpha(line[x]);
            sum[(y + 1) * stride + x + 1] = sum[y * stride + x + 1] + row;
        }
    }
    QImage out = mask;
    for (int y = 0; y < h; y++) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        int top = qMax(0, y - radius), bottom = qMin(h, y + radius + 1);
        for (int x = 0; x < w; x++) {
            int a = qAlpha(line[x]);
            if (!a)
                continue;
            int left = qMax(0, x - radius), right = qMin(w, x + radius + 1);
            quint32 total = sum[bottom * stride + right] - sum[top * stride + right] -
                            sum[bottom * stride + left] + sum[top * stride + left];
            int avg = int(total / ((bottom - top) * (right - left)));
            int alpha = qMin(a, avg);
            line[x] = qPremultiply(qRgba(26, 211, 178, alpha));
        }
    }
    return out;
}

QImage colorPreview(const QImage &photo, const QImage &mask, QColor target) {
    QSize size = photo.size();
    if (size.width() > 768 || size.height() > 768)
        size = size.scaled(768, 768, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
    auto out = photo.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_RGB32);
    auto selection = mask.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Match Pillow's luminance and fabric-midtone mapping at preview resolution.
    auto light = [](QRgb p) { return (19595 * qRed(p) + 38470 * qGreen(p) + 7471 * qBlue(p) + 32768) >> 16; };
    std::array<int, 256> core{}, all{};
    int strong = 0, covered = 0;
    for (int y = 0; y < size.height(); y++) {
        auto *p = reinterpret_cast<const QRgb *>(out.constScanLine(y));
        auto *m = reinterpret_cast<const QRgb *>(selection.constScanLine(y));
        for (int x = 0; x < size.width(); x++) {
            int alpha = qAlpha(m[x]);
            if (!alpha)
                continue;
            int l = light(p[x]);
            ++all[l];
            ++covered;
            if (alpha >= 128) {
                ++core[l];
                ++strong;
            }
        }
    }
    if (!covered)
        return out;
    const auto &hist = strong ? core : all;
    int pivot = 0, remaining = ((strong ? strong : covered) + 1) / 2;
    while (pivot < 255 && (remaining -= hist[pivot]) > 0)
        ++pivot;
    if (target == Qt::black)
        target = QColor(12, 12, 12);
    else if (target == Qt::white)
        target = QColor(243, 243, 243);
    QRgb table[256];
    for (int l = 0; l < 256; l++) {
        auto apply = [=](int c) {
            if (l == pivot)
                return c;
            return int(std::nearbyint(l < pivot ? double(c * l) / pivot
                                                : c + double((255 - c) * (l - pivot)) / (255 - pivot)));
        };
        table[l] = qRgb(apply(target.red()), apply(target.green()), apply(target.blue()));
    }
    for (int y = 0; y < size.height(); y++) {
        auto *p = reinterpret_cast<QRgb *>(out.scanLine(y));
        auto *m = reinterpret_cast<const QRgb *>(selection.constScanLine(y));
        for (int x = 0; x < size.width(); x++) {
            int a = qAlpha(m[x]);
            if (!a)
                continue;
            QRgb src = p[x], dst = table[light(src)];
            auto mix = [a](int s, int d) { return (s * (255 - a) + d * a + 127) / 255; };
            p[x] =
                qRgb(mix(qRed(src), qRed(dst)), mix(qGreen(src), qGreen(dst)), mix(qBlue(src), qBlue(dst)));
        }
    }
    return out;
}
