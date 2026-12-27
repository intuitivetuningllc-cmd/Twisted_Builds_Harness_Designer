// SPDX-License-Identifier: GPL-3.0-or-later
#include "ReleaseDownloader.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QTest>
#include <QTimer>

using namespace tbh;
using namespace Qt::StringLiterals;

namespace {
class Reply : public QNetworkReply
{
    QByteArray body;
public:
    Reply(const QNetworkRequest &request, const QByteArray &bytes, NetworkError failure, bool unsafeRedirect, QObject *parent)
        : QNetworkReply(parent), body(bytes)
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
        open(ReadOnly | Unbuffered);
        QTimer::singleShot(0, this, [this, failure, unsafeRedirect] {
            if (unsafeRedirect) emit redirected(QUrl(u"https://example.invalid/file"_s));
            if (isFinished()) return;
            emit readyRead();
            if (isFinished()) return;
            if (failure != NoError) setError(failure, u"Simulated connection failure"_s);
            setFinished(true);
            emit finished();
        });
    }
    void abort() override
    {
        if (isFinished()) return;
        setError(OperationCanceledError, u"Canceled"_s);
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override { return body.size() + QNetworkReply::bytesAvailable(); }
    qint64 readData(char *output, qint64 length) override
    {
        const auto count = std::min(length, qint64(body.size()));
        if (count == 0) return -1;
        std::copy_n(body.constData(), count, output);
        body.remove(0,count);
        return count;
    }
};

class Manager : public QNetworkAccessManager
{
public:
    QByteArray body = "fixture";
    QNetworkReply::NetworkError failure = QNetworkReply::NoError;
    bool unsafeRedirect = false;
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        return new Reply(request, body, failure, unsafeRedirect, this);
    }
};
}

class DownloadTests : public QObject
{
    Q_OBJECT
private slots:
    void transfer()
    {
        Manager manager;
        QProgressDialog progress;
        QString error;
        const auto url = io::updates::repositoryApi();
        const auto get = [&](int limit = 100) {
            return app::downloadReleaseAsset(manager, progress, url, limit, &error);
        };
        QCOMPARE(get(), manager.body);
        QVERIFY(error.isEmpty());
        QVERIFY(get(6).isEmpty());
        QVERIFY(!error.isEmpty());
        manager.unsafeRedirect = true;
        QVERIFY(get().isEmpty());
        manager.unsafeRedirect = false;
        manager.failure = QNetworkReply::RemoteHostClosedError;
        QVERIFY(get().isEmpty());
        manager.body.clear();
        manager.failure = QNetworkReply::HostNotFoundError;
        QVERIFY(get().isEmpty());
        manager.failure = QNetworkReply::SslHandshakeFailedError;
        QVERIFY(get().isEmpty());
        QVERIFY(app::downloadReleaseAsset(manager, progress, QUrl(u"http://github.com/file"_s), 100, &error).isEmpty());
    }
};

QTEST_MAIN(DownloadTests)
#include "tst_releasedownload.moc"
