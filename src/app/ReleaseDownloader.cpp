// SPDX-License-Identifier: GPL-3.0-or-later
#include "ReleaseDownloader.h"
#include "DevelopmentProfile.h"
#include "LibraryStore.h"
#include "model/HarnessModel.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QTimer>

namespace tbh::app {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::ReleaseDownloader) };

bool allowed(const QUrl &url)
{
    const auto host = url.host();
    return url.scheme() == u"https" && url.userInfo().isEmpty() && url.port(443) == 443
        && (host == u"api.github.com" || host == u"github.com" || host == u"release-assets.githubusercontent.com"
            || host == u"objects.githubusercontent.com");
}

} // namespace

QByteArray downloadReleaseAsset(QNetworkAccessManager &manager, QProgressDialog &progress, const QUrl &url,
                    qint64 maximum, QString *error)
{
    error->clear();
    if (!allowed(url) || maximum <= 0 || progress.wasCanceled()) {
        *error = Tr::tr("Invalid release request.");
        return {};
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    request.setMaximumRedirectsAllowed(4);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setRawHeader("User-Agent", "TwistedHarnessDesigner/" TBH_APP_VERSION);
    QNetworkReply *reply = manager.get(request);
    reply->setReadBufferSize(256 * 1024);
    QEventLoop loop;
    QByteArray data;
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl &target) {
        if (allowed(target)) emit reply->redirectAllowed();
        else reply->abort();
    });
    QObject::connect(&progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
        if (reply->bytesAvailable() > maximum - data.size()) {
            reply->abort();
            return;
        }
        data.append(reply->readAll());
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    timeout.start(300000);
    if (!reply->isFinished()) loop.exec();
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = reply->error() == QNetworkReply::NoError && status == 200 && allowed(reply->url())
        && !data.isEmpty() && !progress.wasCanceled();
    reply->deleteLater();
    if (!ok) {
        *error = Tr::tr("The GitHub download failed or was interrupted. Check your connection and try again.");
        return {};
    }
    return data;
}

void checkForUpdates(QWidget *parent, HarnessModel &model, io::updates::Kind kind)
{
    using namespace io::updates;
    const QString title = kind == Kind::Application ? Tr::tr("Application updates") : Tr::tr("Catalog updates");
    const auto key = trustedKey();
    if (key.isEmpty() || (kind == Kind::Application && platform().isEmpty())) {
        QMessageBox::warning(parent, title, Tr::tr("Verified updates require a supported platform and a trusted release key."));
        return;
    }
    QNetworkAccessManager manager;
    QProgressDialog progress(Tr::tr("Checking GitHub releases…"), Tr::tr("Cancel"), 0, 0, parent);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.show();
    QString error;
    const auto fail = [&] {
        progress.hide();
        if (!progress.wasCanceled()) QMessageBox::warning(parent, title, error);
    };
    const auto listing = downloadReleaseAsset(manager, progress, repositoryApi(), 8 * 1024 * 1024, &error);
    if (listing.isEmpty()) return fail();
    const auto tag = newestTag(listing, kind, model.userLibrary(), &error);
    if (!error.isEmpty()) return fail();
    if (tag.isEmpty()) {
        progress.hide();
        QMessageBox::information(parent, title, Tr::tr("No newer stable release was found."));
        return;
    }
    const auto name = manifestName(kind);
    const auto manifest = downloadReleaseAsset(manager, progress, downloadUrl(tag, name), 16384, &error);
    if (manifest.isEmpty()) return fail();
    const auto signature = downloadReleaseAsset(manager, progress, downloadUrl(tag, name + u".sig"_s), 64, &error);
    if (signature.isEmpty()) return fail();
    const auto release = authenticate(manifest, signature, key, kind, tag, model.userLibrary(), &error);
    if (!release) return fail();
    progress.hide();
    if (QMessageBox::question(parent, title, Tr::tr("Download verified release %1 (%2 bytes)?").arg(tag).arg(release->size),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    progress.setLabelText(Tr::tr("Downloading %1…").arg(release->asset));
    progress.show();
    const auto payload = downloadReleaseAsset(manager, progress, downloadUrl(tag, release->asset), release->size, &error);
    if (payload.isEmpty()) return fail();
    progress.hide();
    if (kind == Kind::Application) {
        const auto directory = profileDataDirectory() + u"/updates"_s;
        if (!stageApplication(*release, payload, directory, &error)) return fail();
        QMessageBox::information(parent, title, Tr::tr("Verified download saved to %1. Close the application before installing.")
            .arg(QDir::toNativeSeparators(QDir(directory).filePath(release->asset))));
        return;
    }
    const auto current = model.userLibrary();
    const auto next = stageCatalog(*release, payload, current, &error);
    if (!next) return fail();
    const auto count = next->catalogParts.size() - current.catalogParts.size();
    if (QMessageBox::question(parent, title, Tr::tr("Add %1 records from %2 to your library?").arg(count).arg(tag),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    if (model.userLibrary() != current || !libraryStore::saveUserLibrary(*next, &error, &current)) {
        if (error.isEmpty()) error = Tr::tr("The library changed during review. Check again.");
        return fail();
    }
    model.setUserLibrary(*next);
    QMessageBox::information(parent, title, Tr::tr("Catalog %1 installed.").arg(tag));
}

} // namespace tbh::app
