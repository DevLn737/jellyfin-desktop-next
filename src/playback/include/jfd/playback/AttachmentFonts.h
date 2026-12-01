#pragma once

#include <jfd/api/Models.h>

#include <QObject>
#include <QString>

#include <cstdint>
#include <functional>

namespace jfd::api {
  class JellyfinClient;
}

namespace jfd::playback {

  // The fonts an MKV carries for its ASS subtitles. mpv reads them from the
  // file when it plays the file itself; a transcode sends the subtitles
  // apart from the file, and without its fonts libass draws styled
  // subtitles (signs, karaoke) in a fallback font. This fetches them
  // (MediaAttachments) into a folder of their own, for mpv's sub-fonts-dir.
  class AttachmentFonts : public QObject {
    Q_OBJECT

  public:
    // root: a cache folder; the fonts of the last few sources are kept.
    AttachmentFonts(api::JellyfinClient& client, QString root, QObject* parent = nullptr);

    // Fonts are needed: the source has fonts and ASS/SSA subtitles, and the
    // server will not send the file itself (a transcode).
    static bool needed(const api::MediaSource& source);

    // done gets the folder with the source's fonts, or an empty string when
    // none could be fetched. It runs once, at the latest after timeoutMs:
    // fonts still on the way then are left for the next time.
    void fetch(const api::MediaSource& source, std::function<void(QString folder)> done,
               int timeoutMs = 8000);

    // How many sources' fonts the cache keeps.
    static constexpr int KeptSources = 6;

  private:
    void prune(const QString& keep) const;

    api::JellyfinClient& m_client;
    QString m_root;
  };

} // namespace jfd::playback
