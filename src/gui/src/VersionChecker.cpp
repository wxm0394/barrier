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

#include "VersionChecker.h"
#include "common/Version.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrl>

namespace {

constexpr const char* kLatestReleaseApiUrl =
    "https://api.github.com/repos/wxm0394/barrier/releases/latest";

QString normalizeVersion(QString v)
{
    v = v.trimmed();
    if (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V'))) {
        v.remove(0, 1);
    }
    const int dashIdx = v.indexOf(QLatin1Char('-'));
    if (dashIdx >= 0) {
        v = v.left(dashIdx);
    }
    return v;
}

QNetworkRequest makeRequest(const QUrl& url, int timeoutMs, bool isGitHubApi)
{
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Barrier-Updater/%1").arg(QStringLiteral(BARRIER_VERSION)));
    if (isGitHubApi) {
        req.setRawHeader("Accept", "application/vnd.github+json");
    }
    req.setTransferTimeout(timeoutMs);
    return req;
}

} // namespace

VersionChecker::VersionChecker(QObject* parent)
    : QObject(parent)
{
}

VersionChecker::~VersionChecker()
{
    cleanupDownload(true);
}

QNetworkAccessManager* VersionChecker::ensureManager()
{
    if (m_manager == nullptr) {
        m_manager = new QNetworkAccessManager(this);
    }
    return m_manager;
}

QString VersionChecker::expectedAssetSuffix()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("-windows-x64-setup.exe");
#elif defined(Q_OS_LINUX)
    const QString arch = QSysInfo::currentCpuArchitecture().toLower();
    if (arch == QStringLiteral("arm64") || arch == QStringLiteral("aarch64")) {
        return QStringLiteral("-linux-aarch64.AppImage");
    }
    return QStringLiteral("-linux-x86_64.AppImage");
#elif defined(Q_OS_MAC)
    const QString arch = QSysInfo::currentCpuArchitecture().toLower();
    if (arch == QStringLiteral("arm64") || arch == QStringLiteral("aarch64")) {
        return QStringLiteral("-macos-arm64.dmg");
    }
    return QStringLiteral("-macos-x86_64.dmg");
#else
    return QString();
#endif
}

bool VersionChecker::parseReleaseJson(const QByteArray& json,
                                      const QString& assetSuffix,
                                      ReleaseUpdateInfo& out)
{
    out = ReleaseUpdateInfo{};
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }

    const QJsonObject obj = doc.object();
    const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
    if (tag.isEmpty()) {
        return false;
    }

    out.tagName = tag;
    out.version = normalizeVersion(tag);
    out.releaseUrl = obj.value(QStringLiteral("html_url")).toString().trimmed();

    const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue& val : assets) {
        const QJsonObject asset = val.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        const QString url = asset.value(QStringLiteral("browser_download_url")).toString();
        if (!assetSuffix.isEmpty() && name.endsWith(assetSuffix)) {
            out.assetName = name;
            out.assetUrl = url;
        } else if (name == QStringLiteral("SHA256SUMS.txt")) {
            out.checksumsUrl = url;
        }
    }
    return !out.version.isEmpty();
}

QString VersionChecker::extractSha256ForAsset(const QByteArray& sumsContent,
                                              const QString& assetName)
{
    if (assetName.isEmpty()) {
        return QString();
    }
    static const QRegularExpression lineRe(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
    const QString text = QString::fromUtf8(sumsContent);
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QRegularExpressionMatch m = lineRe.match(rawLine.trimmed());
        if (m.hasMatch() && m.captured(2).trimmed() == assetName) {
            return m.captured(1).toLower();
        }
    }
    return QString();
}

void VersionChecker::checkLatest(bool userInitiated)
{
    if (m_checkInProgress) {
        return;
    }
    m_checkInProgress = true;
    m_userInitiated = userInitiated;

    QNetworkReply* reply = ensureManager()->get(
        makeRequest(QUrl(QString::fromLatin1(kLatestReleaseApiUrl)), 15000, true));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        replyFinished(reply);
    });
}

void VersionChecker::replyFinished(QNetworkReply* reply)
{
    m_checkInProgress = false;
    const bool userInitiated = m_userInitiated;
    if (reply == nullptr) {
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        const QString errStr = reply->errorString();
        reply->deleteLater();
        Q_EMIT checkFailed(errStr, userInitiated);
        return;
    }

    const QByteArray payload = reply->readAll();
    reply->deleteLater();

    ReleaseUpdateInfo info;
    if (!parseReleaseJson(payload, expectedAssetSuffix(), info)) {
        Q_EMIT checkFailed(tr("Invalid release metadata received from GitHub."), userInitiated);
        return;
    }

    QString currentVersion = normalizeVersion(QStringLiteral(BARRIER_VERSION));
    if (currentVersion.isEmpty() || currentVersion == QStringLiteral("0.0.0")) {
        currentVersion = normalizeVersion(getVersion());
    }

    if (currentVersion.isEmpty() || currentVersion == QStringLiteral("Unknown")) {
        Q_EMIT checkFailed(tr("Unable to determine current Barrier version."), userInitiated);
        return;
    }

    if (compareVersions(currentVersion, info.version) > 0) {
        Q_EMIT updateFound(info.version);
        Q_EMIT updateAvailable(info, userInitiated);
    } else {
        Q_EMIT alreadyUpToDate(currentVersion, userInitiated);
    }
}

void VersionChecker::downloadAndVerify(const ReleaseUpdateInfo& info, const QString& destFilePath)
{
    cleanupDownload(true);

    if (info.assetUrl.isEmpty() || info.checksumsUrl.isEmpty() || info.assetName.isEmpty()) {
        Q_EMIT downloadFailed(tr("Release is missing installer asset or SHA256SUMS.txt."));
        return;
    }

    m_pendingUpdate = info;
    m_downloadDestPath = destFilePath;
    m_expectedSha256.clear();

    QNetworkReply* sumsReply = ensureManager()->get(
        makeRequest(QUrl(info.checksumsUrl), 15000, false));
    m_activeDownloadReply = sumsReply;

    connect(sumsReply, &QNetworkReply::finished, this, [this, sumsReply]() {
        if (m_activeDownloadReply != sumsReply) {
            sumsReply->deleteLater();
            return;
        }
        m_activeDownloadReply.clear();

        if (sumsReply->error() != QNetworkReply::NoError) {
            const QString errStr = sumsReply->errorString();
            sumsReply->deleteLater();
            Q_EMIT downloadFailed(tr("Failed to download SHA256SUMS.txt: %1").arg(errStr));
            return;
        }

        const QByteArray sumsData = sumsReply->readAll();
        sumsReply->deleteLater();

        const QString expected = extractSha256ForAsset(sumsData, m_pendingUpdate.assetName);
        if (expected.isEmpty()) {
            Q_EMIT downloadFailed(
                tr("Checksum for %1 not found in SHA256SUMS.txt.").arg(m_pendingUpdate.assetName));
            return;
        }
        startAssetDownload(expected);
    });
}

void VersionChecker::startAssetDownload(const QString& expectedSha256)
{
    m_expectedSha256 = expectedSha256;

    QFileInfo fi(m_downloadDestPath);
    QDir().mkpath(fi.absolutePath());

    m_downloadFile = std::make_unique<QFile>(m_downloadDestPath);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString errStr = m_downloadFile->errorString();
        cleanupDownload(true);
        Q_EMIT downloadFailed(tr("Cannot write update file: %1").arg(errStr));
        return;
    }
    m_downloadHash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);

    QNetworkReply* assetReply = ensureManager()->get(
        makeRequest(QUrl(m_pendingUpdate.assetUrl), 120000, false));
    m_activeDownloadReply = assetReply;

    connect(assetReply, &QNetworkReply::downloadProgress,
            this, &VersionChecker::downloadProgress);

    connect(assetReply, &QNetworkReply::readyRead, this, [this, assetReply]() {
        if (!m_downloadFile || !m_downloadHash) {
            return;
        }
        const QByteArray chunk = assetReply->readAll();
        if (chunk.isEmpty()) {
            return;
        }
        if (m_downloadFile->write(chunk) != chunk.size()) {
            assetReply->abort();
            return;
        }
        m_downloadHash->addData(chunk);
    });

    connect(assetReply, &QNetworkReply::finished, this, [this, assetReply]() {
        const bool isActive = (m_activeDownloadReply == assetReply);
        m_activeDownloadReply.clear();

        if (!isActive) {
            assetReply->deleteLater();
            return;
        }

        if (assetReply->error() != QNetworkReply::NoError) {
            const bool cancelled = (assetReply->error() == QNetworkReply::OperationCanceledError);
            const QString errStr = assetReply->errorString();
            assetReply->deleteLater();
            cleanupDownload(true);
            if (!cancelled) {
                Q_EMIT downloadFailed(tr("Download failed: %1").arg(errStr));
            }
            return;
        }

        // Flush any remaining buffered bytes
        const QByteArray tail = assetReply->readAll();
        if (!tail.isEmpty() && m_downloadFile && m_downloadHash) {
            if (m_downloadFile->write(tail) != tail.size()) {
                assetReply->deleteLater();
                cleanupDownload(true);
                Q_EMIT downloadFailed(tr("Failed to write downloaded update file."));
                return;
            }
            m_downloadHash->addData(tail);
        }
        assetReply->deleteLater();

        if (!m_downloadFile || !m_downloadHash) {
            cleanupDownload(true);
            Q_EMIT downloadFailed(tr("Internal update state error."));
            return;
        }

        m_downloadFile->flush();
        m_downloadFile->close();
        const QString actualSha = QString::fromLatin1(m_downloadHash->result().toHex()).toLower();
        const QString savedPath = m_downloadDestPath;
        const ReleaseUpdateInfo info = m_pendingUpdate;

        if (actualSha != m_expectedSha256) {
            cleanupDownload(true);
            Q_EMIT downloadFailed(
                tr("SHA-256 verification failed (expected %1, got %2).")
                    .arg(m_expectedSha256.left(12), actualSha.left(12)));
            return;
        }

        cleanupDownload(false);
        Q_EMIT downloadVerified(savedPath, info);
    });
}

void VersionChecker::cancelDownload()
{
    cleanupDownload(true);
}

void VersionChecker::cleanupDownload(bool removePartialFile)
{
    if (m_activeDownloadReply) {
        QNetworkReply* reply = m_activeDownloadReply;
        m_activeDownloadReply.clear();
        reply->abort();
        reply->deleteLater();
    }
    if (m_downloadFile) {
        if (m_downloadFile->isOpen()) {
            m_downloadFile->close();
        }
        if (removePartialFile && !m_downloadDestPath.isEmpty()) {
            QFile::remove(m_downloadDestPath);
        }
        m_downloadFile.reset();
    }
    m_downloadHash.reset();
}

int VersionChecker::compareVersions(const QString& left, const QString& right)
{
    const QString normLeft = normalizeVersion(left);
    const QString normRight = normalizeVersion(right);
    if (normLeft.compare(normRight) == 0)
        return 0;

    const QStringList leftSplit = normLeft.split(QLatin1Char('.'));
    if (leftSplit.size() != 3)
        return 1;

    const QStringList rightSplit = normRight.split(QLatin1Char('.'));
    if (rightSplit.size() != 3)
        return -1;

    const int leftMajor = leftSplit.at(0).toInt();
    const int leftMinor = leftSplit.at(1).toInt();
    const int leftRev = leftSplit.at(2).toInt();

    const int rightMajor = rightSplit.at(0).toInt();
    const int rightMinor = rightSplit.at(1).toInt();
    const int rightRev = rightSplit.at(2).toInt();

    const bool rightWins =
        (rightMajor > leftMajor) ||
        ((rightMajor >= leftMajor) && (rightMinor > leftMinor)) ||
        ((rightMajor >= leftMajor) && (rightMinor >= leftMinor) && (rightRev > leftRev));

    return rightWins ? 1 : -1;
}

QString VersionChecker::getVersion()
{
    if (m_app.isEmpty()) {
        return QStringLiteral(BARRIER_VERSION);
    }

    QProcess process;
    process.start(m_app, QStringList() << "--version");

    process.setReadChannel(QProcess::StandardOutput);
    if (process.waitForStarted() && process.waitForFinished())
    {
        static const QRegularExpression rx(QStringLiteral("(\\d+\\.\\d+\\.\\d+)"));
        QString text = process.readLine();
        const auto match = rx.match(text);
        if (match.hasMatch())
        {
            return match.captured(1);
        }
    }

    return tr("Unknown");
}
