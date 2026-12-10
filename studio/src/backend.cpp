#include "backend.h"
#include "maskrender.h"
#include <QBitArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>
#include <algorithm>

namespace {
const QColor overlay(26, 211, 178);
QSize workingSize(QSize size) {
    if (size.width() <= 1536 && size.height() <= 1536)
        return size;
    return size.scaled(1536, 1536, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
}
QImage blankMask(QSize size) {
    QImage mask(size, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    return mask;
}
QImage coverage(QImage mask, QSize size) {
    auto gray = mask.convertToFormat(QImage::Format_Alpha8);
    gray.reinterpretAsFormat(QImage::Format_Grayscale8);
    return gray.size() == size ? gray : gray.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
bool anyCoverage(const QImage &mask) {
    for (int y = 0; y < mask.height(); ++y) {
        auto row = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
        for (int x = 0; x < mask.width(); ++x)
            if (qAlpha(row[x]))
                return true;
    }
    return false;
}
QPointF position(double x, double y, QSize size) {
    return {qBound(0., x, 1.) * (size.width() - 1), qBound(0., y, 1.) * (size.height() - 1)};
}
// Compare hue separately from brightness, so a shirt's folds can join the same region.
QImage region(QImage photo, QImage mask, QPoint seed, int tolerance, bool subtract) {
    photo = photo.scaled(mask.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                .convertToFormat(QImage::Format_RGB32);
    QRgb origin = photo.pixel(seed);
    int h, s, v;
    QColor::fromRgb(origin).getHsv(&h, &s, &v);
    int w = photo.width(), n = w * photo.height();
    QBitArray visited(n);
    QList<int> queue;
    auto visit = [&](int i, QRgb from) {
        if (visited.testBit(i))
            return;
        int x = i % w, y = i / w;
        QRgb pixel = photo.pixel(x, y);
        // A sharp boundary may separate two similarly colored objects. A neighbor
        // rejected along this edge can still be reached through a gentler one.
        int contrast = std::max({qAbs(qRed(pixel) - qRed(from)), qAbs(qGreen(pixel) - qGreen(from)),
                                 qAbs(qBlue(pixel) - qBlue(from))});
        if (contrast > 18 + tolerance / 2)
            return;
        visited.setBit(i);
        int hh, ss, vv;
        QColor::fromRgb(pixel).getHsv(&hh, &ss, &vv);
        int dh = qAbs(hh - h);
        dh = qMin(dh, 360 - dh);
        bool similar = s >= 48 ? (ss >= 32 && dh <= 5 + tolerance / 2 && qAbs(ss - s) <= 42 + tolerance)
                               : (ss < 48 + tolerance / 2);
        if (!similar || qAbs(vv - v) > 30 + tolerance * 1.7)
            return;
        mask.setPixelColor(x, y, subtract ? QColor(Qt::transparent) : overlay);
        queue.append(i);
    };
    visit(seed.y() * w + seed.x(), origin);
    for (qsizetype j = 0; j < queue.size(); ++j) {
        int i = queue[j];
        QRgb from = photo.pixel(i % w, i / w);
        if (i % w)
            visit(i - 1, from);
        if (i % w < w - 1)
            visit(i + 1, from);
        if (i >= w)
            visit(i - w, from);
        if (i + w < n)
            visit(i + w, from);
    }
    return mask;
}
} // namespace

Backend::Backend(QObject *parent) : QObject(parent) {
    const QString installed =
        QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../share/a16-studio/edit.py");
    m_helper = qEnvironmentVariable("A16_EDITOR_SCRIPT", QFileInfo::exists(installed)
                                                             ? installed
                                                             : QStringLiteral(A16_SOURCE_DIR "/edit.py"));
    connect(&m_picker, &FilePicker::failed, this, &Backend::finish);
    connect(&m_picker, &FilePicker::openSelected, this, [this](QUrl url) {
        if (m_purpose == "photo")
            openPhoto(url.toLocalFile());
        else
            openMask(url.toLocalFile());
    });
    connect(&m_picker, &FilePicker::exportSelected, this,
            [this](QUrl url) { save(url.toLocalFile(), m_purpose == "saveMask"); });
    connect(&m_client, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            finish(m_client.errorString());
    });
    connect(&m_client, &QProcess::readyReadStandardOutput, this, &Backend::readProgress);
    connect(&m_client, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_cancelled && (code == 130 || code == 0)) {
            finish(tr("Edit cancelled"));
            return;
        }
        if (code || status != QProcess::NormalExit) {
            finish(QString::fromUtf8(m_client.readAllStandardError()).trimmed().right(1200));
            return;
        }
        QString output = m_temp.filePath("output.png");
        readAsync([output] { return QImage(output); },
                  [this](QImage img) {
                      if (m_cancelled) {
                          finish(tr("Edit cancelled"));
                          return;
                      }
                      if (img.isNull() || img.size() != m_photo.size()) {
                          finish(tr("Invalid output image."));
                          return;
                      }
                      remember();
                      m_state.result = img;
                      finish(tr("Edit ready"));
                      emit resultReady();
                  });
    });
    m_server.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_server, &QProcess::readyReadStandardOutput, this, [this] {
        m_log = (m_log + QString::fromUtf8(m_server.readAllStandardOutput())).right(8000);
        if (!m_pending.isEmpty() && !m_cancelled && m_log.contains("listening on:")) {
            m_pending.clear();
            m_startup.stop();
            startClient();
        }
    });
    connect(&m_server, &QProcess::finished, this, [this] {
        if (!m_pending.isEmpty()) {
            m_pending.clear();
            m_startup.stop();
            finish(m_cancelled ? tr("Edit cancelled") : tr("Server stopped. %1").arg(m_log.right(500)));
        }
    });
    connect(&m_server, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            m_pending.clear();
            m_startup.stop();
            finish(m_server.errorString());
        }
    });
    m_startup.setSingleShot(true);
    connect(&m_startup, &QTimer::timeout, this, [this] {
        m_pending.clear();
        m_server.kill();
        finish(tr("Timed out starting Ideogram."));
    });
}
Backend::~Backend() {
    disconnect(&m_client, nullptr, this, nullptr);
    disconnect(&m_server, nullptr, this, nullptr);
    if (m_client.state() != QProcess::NotRunning) {
        m_client.kill();
        m_client.waitForFinished(3000);
    }
    if (m_server.state() != QProcess::NotRunning) {
        m_server.terminate();
        if (!m_server.waitForFinished(2500)) {
            m_server.kill();
            m_server.waitForFinished(1500);
        }
    }
}
void Backend::readAsync(std::function<QImage()> work, std::function<void(QImage)> done) {
    auto *watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [watcher, done] {
        auto im = watcher->result();
        watcher->deleteLater();
        done(im);
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}
void Backend::update() {
    if (m_previewMaskKey && effectiveMask().cacheKey() != m_previewMaskKey) {
        m_previewMaskKey = 0;
        m_preview = {};
        m_previewQueued = false;
        emit previewChanged();
    }
    ++m_revision;
    emit changed();
}
void Backend::finish(const QString &message) {
    m_modelJob = false;
    m_cancelled = false;
    m_stepsDone = m_stepsTotal = 0;
    m_status = message;
    m_busy = false;
    update();
}
QImage Backend::image(const QString &key) const {
    if (key == "preview")
        return m_preview;
    if (key == "mask")
        return effectiveMask();
    if (key == "result")
        return m_state.result;
    return m_photo;
}
void Backend::remember() {
    m_undo.append(m_state);
    qsizetype bytes = 0;
    for (const auto &s : m_undo)
        bytes += s.mask.sizeInBytes() + s.result.sizeInBytes();
    while (m_undo.size() > 1 && (m_undo.size() > 16 || bytes > 160 * 1024 * 1024)) {
        auto old = m_undo.takeFirst();
        bytes -= old.mask.sizeInBytes() + old.result.sizeInBytes();
    }
    m_redo.clear();
    m_state.id = ++m_serial;
}
void Backend::choose(const QString &purpose) {
    if (m_busy)
        return;
    m_purpose = purpose;
    if (purpose == "photo" || purpose == "mask")
        m_picker.openImage();
    else {
        QString folder = m_path.startsWith(":/")
                             ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                             : QFileInfo(m_path).absolutePath();
        QString name =
            QFileInfo(m_name).completeBaseName() + (purpose == "saveMask" ? "-mask.png" : "-edited.png");
        m_picker.exportPng(QUrl::fromLocalFile(QDir(folder).filePath(name)));
    }
}
void Backend::openPhoto(const QString &path) {
    if (m_busy || path.isEmpty())
        return;
    m_busy = true;
    m_status = tr("Opening photo…");
    emit changed();
    readAsync(
        [path] {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            return reader.read();
        },
        [this, path](QImage photo) {
            if (photo.isNull()) {
                finish(tr("Could not open the photo."));
                return;
            }
            m_photo = photo;
            m_path = path;
            m_name = QFileInfo(path).fileName();
            m_state = {blankMask(workingSize(photo.size())), {}, ++m_serial, false};
            m_saved = m_state.id;
            m_undo.clear();
            m_redo.clear();
            ++m_photoVersion;
            QFile::remove(m_temp.filePath("source.png"));
            finish({});
            emit photoReady();
        });
}
void Backend::openMask(const QString &path) {
    if (m_busy || m_photo.isNull())
        return;
    m_busy = true;
    emit changed();
    readAsync(
        [path, size = m_photo.size(), grid = m_state.mask.size()] {
            QImage in(path);
            if (in.isNull() || in.size() != size)
                return QImage();
            auto gray = in.convertToFormat(QImage::Format_Grayscale8)
                            .scaled(grid, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            gray.reinterpretAsFormat(QImage::Format_Alpha8);
            QImage mask(grid, QImage::Format_ARGB32_Premultiplied);
            mask.fill(overlay);
            mask.setAlphaChannel(gray);
            return mask;
        },
        [this](QImage m) {
            if (m.isNull()) {
                finish(tr("Mask dimensions must match the photo."));
                return;
            }
            remember();
            m_state.softness = 0;
            m_state.mask = m;
            m_state.hasMask = anyCoverage(m);
            m_state.result = {};
            finish({});
        });
}
void Backend::save(const QString &path, bool mask) {
    if (m_busy || path.isEmpty() || (mask ? !selected() : !hasResult()))
        return;
    if (!m_path.startsWith(":/") &&
        QFileInfo(path).canonicalFilePath() == QFileInfo(m_path).canonicalFilePath()) {
        finish(tr("Choose a different file to preserve the original."));
        return;
    }
    m_busy = true;
    emit changed();
    auto im = mask ? effectiveMask() : m_state.result;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, mask] {
        auto error = watcher->result();
        watcher->deleteLater();
        if (error.isEmpty() && (!mask || !hasResult()))
            m_saved = m_state.id;
        finish(error.isEmpty() ? tr("PNG saved") : error);
    });
    watcher->setFuture(QtConcurrent::run([im, path, mask, size = m_photo.size()] {
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly))
            return file.errorString();
        if (!(mask ? coverage(im, size) : im).save(&file, "PNG"))
            return QStringLiteral("PNG encoding failed");
        if (!file.commit())
            return file.errorString();
        return QString();
    }));
}
void Backend::beginStroke(double x, double y, double radius, bool erase) {
    if (m_busy || m_photo.isNull() || (erase && !selected()))
        return;
    remember();
    m_state.result = {};
    m_stroke = true;
    m_erase = erase;
    m_radius = qMax(.6, radius * m_state.mask.width() / m_photo.width());
    m_last = position(x, y, m_state.mask.size());
    extendStroke(x, y);
}
void Backend::extendStroke(double x, double y) {
    if (!m_stroke)
        return;
    auto point = position(x, y, m_state.mask.size());
    QPainter painter(&m_state.mask);
    painter.setRenderHint(QPainter::Antialiasing);
    if (m_erase)
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
    painter.setPen(QPen(overlay, m_radius * 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (point == m_last)
        painter.drawPoint(point);
    else
        painter.drawLine(m_last, point);
    painter.end();
    m_last = point;
    if (!m_erase)
        m_state.hasMask = true;
    update();
}
void Backend::endStroke() {
    if (m_stroke) {
        m_stroke = false;
        if (m_erase)
            m_state.hasMask = anyCoverage(m_state.mask);
        update();
    }
}
void Backend::selectAt(double x, double y, int tolerance, bool subtract) {
    if (m_busy || m_photo.isNull() || (subtract && !selected()))
        return;
    m_busy = true;
    m_status = tr("Selecting connected colors…");
    emit changed();
    readAsync([im = m_photo, mask = m_state.mask, seed = position(x, y, m_state.mask.size()).toPoint(),
               tolerance, subtract] { return region(im, mask, seed, tolerance, subtract); },
              [this](QImage mask) {
                  if (m_state.mask == mask) {
                      finish({});
                      return;
                  }
                  remember();
                  m_state.mask = mask;
                  m_state.hasMask = anyCoverage(mask);
                  m_state.result = {};
                  finish({});
              });
}
void Backend::clearMask() {
    if (m_busy || !selected())
        return;
    remember();
    m_state.mask = blankMask(m_state.mask.size());
    m_state.hasMask = false;
    m_state.result = {};
    finish({});
}
void Backend::undo() {
    if (m_busy || !canUndo())
        return;
    endStroke();
    m_redo.append(m_state);
    m_state = m_undo.takeLast();
    finish({});
}
void Backend::redo() {
    if (m_busy || !canRedo())
        return;
    endStroke();
    m_undo.append(m_state);
    m_state = m_redo.takeLast();
    finish({});
}
void Backend::apply(const QString &value, bool model, int side) {
    if (m_busy || !selected() || value.trimmed().isEmpty())
        return;
    if (!model && !QColor::isValidColorName(value)) {
        finish(tr("Choose a valid color."));
        return;
    }
    if (!m_temp.isValid() || !QFileInfo::exists(m_helper)) {
        finish(tr("The editor helper or temporary directory is unavailable."));
        return;
    }
    m_busy = true;
    m_modelJob = model;
    m_cancelled = false;
    m_status = model ? tr("Preparing photo…") : tr("Applying color…");
    emit changed();
    QString source = m_temp.filePath("source.png"), mask = m_temp.filePath("mask.png"),
            output = m_temp.filePath("output.png");
    m_args = {m_helper, model ? "edit" : "color", source, output, "--mask", mask};
    if (model)
        m_args << "--prompt" << value << "--size" << QString::number(side) << "--trim-padding"
               << "--studio-job";
    else
        m_args << "--color" << value;
    readAsync(
        [photo = m_photo, selection = effectiveMask(), source, mask, output] {
            QFile::remove(output);
            if (!QFileInfo::exists(source) && !photo.save(source)) {
                QFile::remove(source);
                return QImage();
            }
            if (!coverage(selection, photo.size()).save(mask))
                return QImage();
            return selection;
        },
        [this, model](QImage ok) {
            if (m_cancelled) {
                finish(tr("Edit cancelled"));
                return;
            }
            if (ok.isNull()) {
                finish(tr("Could not prepare the photo and mask."));
                return;
            }
            startEdit(model);
        });
}
void Backend::startEdit(bool model) {
    if (model) {
        auto shared = QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation))
                          .filePath("a16-ideogram.sock");
        if (m_server.state() == QProcess::Running)
            m_args << "--socket" << m_socket;
        else if (QFileInfo::exists(shared))
            m_args << "--socket" << shared;
        else {
            m_socket = m_temp.filePath("studio.sock");
            m_args << "--socket" << m_socket;
            m_pending = "start";
            m_log.clear();
            m_status = tr("Starting local Ideogram…");
            emit changed();
            QString models = qEnvironmentVariable("A16_MODELS", QStringLiteral(A16_SOURCE_DIR "/models"));
            m_server.start("python3", {m_helper, "serve", "--models", models, "--socket", m_socket});
            m_startup.start(30000);
            return;
        }
    }
    startClient();
}
void Backend::startClient() {
    if (m_cancelled) {
        finish(tr("Edit cancelled"));
        return;
    }
    m_client.start("python3", m_args);
}
void Backend::cancelJob() {
    if (!cancellable())
        return;
    m_cancelled = true;
    m_status = tr("Cancelling…");
    emit changed();
    if (!m_pending.isEmpty()) {
        m_startup.stop();
        m_server.kill();
    } else if (m_client.state() != QProcess::NotRunning)
        m_client.write("cancel\n");
}
void Backend::readProgress() {
    while (m_client.canReadLine()) {
        auto event = QJsonDocument::fromJson(m_client.readLine()).object();
        if (!m_modelJob || m_cancelled || !event.contains("stage"))
            continue;
        auto stage = event.value("stage").toString();
        m_stepsTotal = 0;
        m_stepsDone = 0;
        if (stage == "sampling") {
            m_stepsDone = event.value("completed").toInt();
            m_stepsTotal = event.value("total").toInt();
            m_status =
                m_stepsTotal ? tr("Sampling %1 of %2").arg(m_stepsDone).arg(m_stepsTotal) : tr("Sampling…");
        } else if (stage == "queued" || stage == "waiting")
            m_status = tr("Queued…");
        else if (stage == "preparing" || stage == "loading" || stage == "loading_model")
            m_status = tr("Preparing model…");
        else if (stage == "conditioning")
            m_status = tr("Encoding prompt…");
        else if (stage == "vae_encode")
            m_status = tr("Encoding reference…");
        else if (stage == "vae_decode" || stage == "encoding")
            m_status = tr("Finishing image…");
        else
            m_status = tr("Generating edit…");
        emit changed();
    }
}
QImage Backend::effectiveMask() const {
    const auto &mask = m_state.mask;
    if (!m_state.softness || mask.isNull())
        return mask;
    int radius = qMax(1, qRound(double(m_state.softness) * mask.width() / m_photo.width()));
    if (m_effectiveKey != mask.cacheKey() || m_effectiveRadius != radius) {
        m_effective = softenMask(mask, radius);
        m_effectiveKey = mask.cacheKey();
        m_effectiveRadius = radius;
    }
    return m_effective;
}
void Backend::setSoftness(int pixels) {
    pixels = qBound(0, pixels, 24);
    if (m_busy || !selected() || m_state.softness == pixels)
        return;
    remember();
    m_state.softness = pixels;
    m_state.result = {};
    finish({});
}
void Backend::previewColor(QColor color) {
    if (!selected() || !color.isValid())
        return;
    m_previewColor = color;
    m_previewMaskKey = effectiveMask().cacheKey();
    m_previewQueued = true;
    if (!m_previewRunning)
        renderPreview();
}
void Backend::renderPreview() {
    auto mask = effectiveMask();
    const auto key = mask.cacheKey();
    m_previewQueued = false;
    m_previewRunning = true;
    readAsync([photo = m_photo, mask, color = m_previewColor] { return colorPreview(photo, mask, color); },
              [this, key](QImage result) {
                  m_previewRunning = false;
                  if (key == m_previewMaskKey) {
                      m_preview = result;
                      ++m_previewVersion;
                      emit previewChanged();
                  }
                  if (m_previewQueued)
                      renderPreview();
              });
}
