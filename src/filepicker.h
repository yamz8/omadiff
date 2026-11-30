#pragma once

#include <QList>
#include <QObject>
#include <QUrl>

// The window asks for a file through this, so tests can hand back a path
// without a portal dialog. Omacut's picker is the one that survives a portal
// which stops answering; PortalFilePicker is that implementation.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    // side is 0 for the first file and 1 for the second. folder is where the
    // dialog opens, or empty for the home directory.
    virtual void pickFile(int side, const QString &folder) = 0;

signals:
    void fileSelected(int side, const QUrl &url);
    // code is "unavailable", "listen" or "failed". detail is the portal's own
    // message for "failed", and empty otherwise. The window translates code.
    void failed(const QString &code, const QString &detail);
};
