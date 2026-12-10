#pragma once
#include "portalfilepicker.h"
#include <QImage>
#include <QProcess>
#include <QQuickImageProvider>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QSize dimensions READ dimensions NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool selected READ selected NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(int photoVersion READ photoVersion NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int softness READ softness NOTIFY changed)
    Q_PROPERTY(bool previewAvailable READ previewAvailable NOTIFY previewChanged)
    Q_PROPERTY(int previewVersion READ previewVersion NOTIFY previewChanged)
    Q_PROPERTY(bool cancellable READ cancellable NOTIFY changed)
    Q_PROPERTY(int stepsDone READ stepsDone NOTIFY changed)
    Q_PROPERTY(int stepsTotal READ stepsTotal NOTIFY changed)
  public:
    int softness() const { return m_state.softness; }
    bool previewAvailable() const { return !m_preview.isNull(); }
    int previewVersion() const { return m_previewVersion; }
    bool cancellable() const { return m_modelJob && !m_cancelled; }
    int stepsDone() const { return m_stepsDone; }
    int stepsTotal() const { return m_stepsTotal; }
    Q_INVOKABLE void setSoftness(int pixels);
    Q_INVOKABLE void previewColor(QColor color);
    Q_INVOKABLE void cancelJob();
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;
    QString name() const { return m_name; }
    QSize dimensions() const { return m_photo.size(); }
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    bool selected() const { return m_state.hasMask; }
    bool hasResult() const { return !m_state.result.isNull(); }
    bool dirty() const { return m_state.id != m_saved; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    int photoVersion() const { return m_photoVersion; }
    int revision() const { return m_revision; }
    QImage image(const QString &name) const;
    Q_INVOKABLE void choose(const QString &purpose);
    Q_INVOKABLE void openPhoto(const QString &path);
    Q_INVOKABLE void openMask(const QString &path);
    Q_INVOKABLE void save(const QString &path, bool mask);
    Q_INVOKABLE void beginStroke(double x, double y, double radius, bool erase);
    Q_INVOKABLE void extendStroke(double x, double y);
    Q_INVOKABLE void endStroke();
    Q_INVOKABLE void selectAt(double x, double y, int tolerance, bool subtract = false);
    Q_INVOKABLE void clearMask();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void apply(const QString &value, bool useModel, int side = 256);
  signals:
    void changed();
    void resultReady();
    void photoReady();
    void previewChanged();

  private:
    struct State {
        QImage mask, result;
        quint64 id = 0;
        bool hasMask = false;
        int softness = 0;
    };
    State m_state;
    QList<State> m_undo, m_redo;
    QImage m_photo, m_preview;
    mutable QImage m_effective;
    mutable qint64 m_effectiveKey = 0;
    mutable int m_effectiveRadius = -1;
    int m_previewVersion = 0, m_stepsDone = 0, m_stepsTotal = 0;
    bool m_previewRunning = false, m_previewQueued = false, m_modelJob = false, m_cancelled = false;
    qint64 m_previewMaskKey = 0;
    QColor m_previewColor;
    QImage effectiveMask() const;
    void renderPreview();
    void readProgress();
    quint64 m_serial = 0, m_saved = 0;
    int m_revision = 0, m_photoVersion = 0;
    bool m_busy = false, m_stroke = false, m_erase = false;
    double m_radius = 1;
    QPointF m_last;
    QString m_name, m_path, m_status, m_purpose, m_helper, m_socket, m_pending, m_log;
    QStringList m_args;
    QTemporaryDir m_temp;
    QProcess m_client, m_server;
    QTimer m_startup;
    PortalFilePicker m_picker;
    void remember();
    void update();
    void finish(const QString &message);
    void startClient();
    void startEdit(bool model);
    void readAsync(std::function<QImage()> work, std::function<void(QImage)> done);
};

class StudioImages : public QQuickImageProvider {
  public:
    explicit StudioImages(Backend *editor) : QQuickImageProvider(Image), backend(editor) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override {
        auto image = backend->image(id.section('/', 0, 0));
        if (size)
            *size = image.size();
        return image;
    }

  private:
    Backend *backend;
};
