// File chooser adapted from Omacut (MIT), Copyright David Heinemeier Hansson.
#pragma once

#include <QList>
#include <QObject>
#include <QUrl>

class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    virtual void openImage() = 0;
    virtual void exportPng(const QUrl &suggestedUrl) = 0;

signals:
    void openSelected(const QUrl &url);
    void exportSelected(const QUrl &url);
    void failed(const QString &message);
};
