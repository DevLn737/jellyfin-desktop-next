#include <jfd/playback/AttachmentFonts.h>

#include <jfd/api/JellyfinClient.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QTimer>
#include <QUrlQuery>
#include <QDebug>

#include <algorithm>
#include <memory>

namespace jfd::playback {

  namespace {
    // A file name safe on every system: the attachment's index first (two
    // fonts may share a name), then the name without folders or odd
    // characters.
    QString localName(const api::MediaAttachment& attachment) {
      QString name = QFileInfo(attachment.fileName).fileName();
      for (QChar& c : name)
        if (!(c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('-') || c == QLatin1Char('_')))
          c = QLatin1Char('_');
      if (name.isEmpty() || name.startsWith(QLatin1Char('.')))
        name = QStringLiteral("font") + (attachment.codec.isEmpty() ? QString() : QLatin1Char('.') + attachment.codec);
      return QString::number(attachment.index) + QLatin1Char('-') + name;
    }

    QString folderName(const QString& sourceId) {
      QString name = sourceId;
      for (QChar& c : name)
        if (!(c.isLetterOrNumber() || c == QLatin1Char('-'))) c = QLatin1Char('_');
      return name;
    }
  } // namespace

  AttachmentFonts::AttachmentFonts(api::JellyfinClient& client, QString root, QObject* parent)
      : QObject(parent), m_client(client), m_root(std::move(root)) {}

  bool AttachmentFonts::needed(const api::MediaSource& source) {
    // The file itself reaches mpv (resolvePlaybackStream): its fonts too.
    if ((source.supportsDirectPlay || source.supportsDirectStream) && source.protocol != QLatin1String("Http"))
      return false;
    const bool fonts =
        std::any_of(source.attachments.begin(), source.attachments.end(), [](const auto& a) { return a.isFont(); });
    const bool styled = std::any_of(source.mediaStreams.begin(), source.mediaStreams.end(), [](const auto& s) {
      const QString codec = s.codec.toLower();
      return s.type == QLatin1String("Subtitle") && (codec == QLatin1String("ass") || codec == QLatin1String("ssa"));
    });
    return fonts && styled;
  }

  void AttachmentFonts::fetch(const api::MediaSource& source, std::function<void(QString)> done, int timeoutMs) {
    struct Run {
      std::function<void(QString)> done;
      QString folder;
      int left = 0;
      int saved = 0;
      bool finished = false;
      void finish() {
        if (finished) return;
        finished = true;
        done(saved > 0 ? folder : QString());
      }
    };
    auto run = std::make_shared<Run>();
    run->done = std::move(done);
    run->folder = QDir(m_root).filePath(folderName(source.id));
    if (m_root.isEmpty() || !QDir().mkpath(run->folder)) {
      run->finish();
      return;
    }
    prune(run->folder);
    // A marker made again changes the folder's time: recently used, for
    // the next prune.
    const QString marker = QDir(run->folder).filePath(QStringLiteral(".used"));
    QFile::remove(marker);
    if (QFile used(marker); !used.open(QIODevice::WriteOnly)) qWarning() << "subtitle fonts: cannot mark" << marker;

    QList<api::MediaAttachment> missing;
    for (const api::MediaAttachment& attachment : source.attachments) {
      if (!attachment.isFont()) continue;
      const QFileInfo file(QDir(run->folder).filePath(localName(attachment)));
      if (file.exists() && file.size() > 0) {
        ++run->saved;
        continue;
      }
      missing.append(attachment);
    }
    if (missing.isEmpty()) {
      run->finish();
      return;
    }
    run->left = static_cast<int>(missing.size());
    QTimer::singleShot(timeoutMs, this, [run] { run->finish(); });
    for (const api::MediaAttachment& attachment : missing) {
      const QString path = QDir(run->folder).filePath(localName(attachment));
      const qsizetype queryStart = attachment.deliveryUrl.indexOf(QLatin1Char('?'));
      const QUrl target =
          queryStart < 0 ? m_client.url(attachment.deliveryUrl)
                         : m_client.url(attachment.deliveryUrl.left(queryStart), QUrlQuery(attachment.deliveryUrl.mid(queryStart + 1)));
      m_client.authorizedGet(target, this,
                             [run, path](api::Result<api::JellyfinClient::RawResponse> response) {
                               if (response && response->httpStatus == 200 && !response->body.isEmpty()) {
                                 // Written whole or not at all: a font cut short would be read next time.
                                 QFile file(path + QStringLiteral(".part"));
                                 if (file.open(QIODevice::WriteOnly) && file.write(response->body) == response->body.size()) {
                                   file.close();
                                   QFile::remove(path);
                                   if (file.rename(path)) ++run->saved;
                                 } else {
                                   file.remove();
                                 }
                               }
                               if (--run->left == 0) run->finish();
                             });
    }
  }

  void AttachmentFonts::prune(const QString& keep) const {
    QDir root(m_root);
    QFileInfoList folders = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    int kept = 0;
    for (const QFileInfo& folder : folders) {
      if (folder.absoluteFilePath() == QFileInfo(keep).absoluteFilePath()) continue;
      if (++kept < KeptSources) continue;
      QDir(folder.absoluteFilePath()).removeRecursively();
    }
  }

} // namespace jfd::playback
