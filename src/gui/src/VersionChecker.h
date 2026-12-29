/*
 * barrier -- mouse and keyboard sharing utility
 * Copyright (C) 2012-2016 Symless Ltd.
 * Copyright (C) 2012 Nick Bolton
 *
 * This package is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * found in the file LICENSE that should have accompanied this file.
 *
 * This package is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

struct ReleaseUpdateInfo {
    QString version;
    QString tagName;
    QString releaseUrl;
    QString assetName;
    QString assetUrl;
    QString checksumsUrl;
};

class VersionChecker : public QObject
{
    Q_OBJECT
public:
    explicit VersionChecker(QObject* parent = nullptr);
    ~VersionChecker() override;

    void checkLatest(bool userInitiated = false);
    void downloadAndVerify(const ReleaseUpdateInfo& info, const QString& destFilePath);
    void cancelDownload();

    QString getVersion();
    void setApp(const QString& app) { m_app = app; }

    static int compareVersions(const QString& left, const QString& right);
    static QString expectedAssetSuffix();
    static bool parseReleaseJson(const QByteArray& json,
                                 const QString& assetSuffix,
                                 ReleaseUpdateInfo& out);
    static QString extractSha256ForAsset(const QByteArray& sumsContent,
                                         const QString& assetName);

public Q_SLOTS:
    void replyFinished(QNetworkReply* reply);

Q_SIGNALS:
    void updateFound(const QString& version);
    void updateAvailable(const ReleaseUpdateInfo& info, bool userInitiated);
    void alreadyUpToDate(const QString& currentVersion, bool userInitiated);
    void checkFailed(const QString& errorMessage, bool userInitiated);
    void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
    void downloadVerified(const QString& filePath, const ReleaseUpdateInfo& info);
    void downloadFailed(const QString& errorMessage);

private:
    QNetworkAccessManager* ensureManager();
    void startAssetDownload(const QString& expectedSha256);
    void cleanupDownload(bool removePartialFile);

    QNetworkAccessManager* m_manager = nullptr;
    QString m_app;
    bool m_checkInProgress = false;
    bool m_userInitiated = false;

    QPointer<QNetworkReply> m_activeDownloadReply;
    std::unique_ptr<QFile> m_downloadFile;
    std::unique_ptr<QCryptographicHash> m_downloadHash;
    ReleaseUpdateInfo m_pendingUpdate;
    QString m_downloadDestPath;
    QString m_expectedSha256;
};
