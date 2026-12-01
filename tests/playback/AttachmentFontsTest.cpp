#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"

#include <jfd/api/JellyfinClient.h>
#include <jfd/playback/AttachmentFonts.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <optional>

using namespace jfd;
using jfd::test::FakeServer;
using jfd::test::HttpRequest;
using jfd::test::HttpResponse;
using jfd::test::waitFor;

namespace {
  api::MediaSource transcodedAnime() {
    api::MediaSource source;
    source.id = QStringLiteral("source1");
    source.protocol = QStringLiteral("File");
    source.supportsTranscoding = true;
    api::MediaStream subtitle;
    subtitle.type = QStringLiteral("Subtitle");
    subtitle.codec = QStringLiteral("ass");
    subtitle.index = 2;
    source.mediaStreams.append(subtitle);
    api::MediaAttachment font;
    font.index = 3;
    font.codec = QStringLiteral("ttf");
    font.fileName = QStringLiteral("../Fancy Font.ttf");
    font.mimeType = QStringLiteral("application/x-truetype-font");
    font.deliveryUrl = QStringLiteral("/Videos/item1/source1/Attachments/3");
    source.attachments.append(font);
    api::MediaAttachment cover;
    cover.index = 4;
    cover.codec = QStringLiteral("mjpeg");
    cover.fileName = QStringLiteral("cover.jpg");
    cover.mimeType = QStringLiteral("image/jpeg");
    cover.deliveryUrl = QStringLiteral("/Videos/item1/source1/Attachments/4");
    source.attachments.append(cover);
    return source;
  }
} // namespace

TEST_CASE("Fonts are needed only for a transcoded file with styled subtitles and fonts") {
  api::MediaSource source = transcodedAnime();
  CHECK(playback::AttachmentFonts::needed(source));

  api::MediaSource direct = source;
  direct.supportsDirectPlay = true;
  CHECK_FALSE(playback::AttachmentFonts::needed(direct));

  api::MediaSource plain = source;
  plain.mediaStreams.front().codec = QStringLiteral("subrip");
  CHECK_FALSE(playback::AttachmentFonts::needed(plain));

  api::MediaSource noFonts = source;
  noFonts.attachments.removeFirst();
  CHECK_FALSE(playback::AttachmentFonts::needed(noFonts));
}

TEST_CASE("Fonts are fetched once into the source's folder, with safe names") {
  int requests = 0;
  FakeServer server([&requests](const HttpRequest& r) -> HttpResponse {
    if (r.path == QLatin1String("/Videos/item1/source1/Attachments/3")) {
      ++requests;
      return {200, QByteArray("font-bytes"), "application/x-truetype-font", 0};
    }
    return {404, {}, {}, 0};
  });
  api::JellyfinClient client(api::ClientIdentity{QStringLiteral("Test"), QStringLiteral("1.0"),
                                                 QStringLiteral("Device"), QStringLiteral("device1")});
  client.setServerUrl(server.url());
  QTemporaryDir root;
  playback::AttachmentFonts fonts(client, root.path());

  std::optional<QString> folder;
  fonts.fetch(transcodedAnime(), [&folder](const QString& f) { folder = f; });
  REQUIRE(waitFor([&] { return folder.has_value(); }));
  REQUIRE_FALSE(folder->isEmpty());
  // Fonts only: the folder also holds its "recently used" marker.
  const QStringList files = QDir(*folder).entryList({QStringLiteral("*.ttf")}, QDir::Files);
  CHECK(files == QStringList{QStringLiteral("3-Fancy_Font.ttf")});
  QFile file(QDir(*folder).filePath(files.value(0)));
  REQUIRE(file.open(QIODevice::ReadOnly));
  CHECK(file.readAll() == QByteArray("font-bytes"));
  CHECK(requests == 1);

  // The second time the cache answers.
  std::optional<QString> again;
  fonts.fetch(transcodedAnime(), [&again](const QString& f) { again = f; });
  REQUIRE(waitFor([&] { return again.has_value(); }));
  CHECK(*again == *folder);
  CHECK(requests == 1);
}

TEST_CASE("Fonts the server does not send leave no folder to use") {
  FakeServer server([](const HttpRequest&) -> HttpResponse { return {404, {}, {}, 0}; });
  api::JellyfinClient client(api::ClientIdentity{QStringLiteral("Test"), QStringLiteral("1.0"),
                                                 QStringLiteral("Device"), QStringLiteral("device1")});
  client.setServerUrl(server.url());
  QTemporaryDir root;
  playback::AttachmentFonts fonts(client, root.path());
  std::optional<QString> folder;
  fonts.fetch(transcodedAnime(), [&folder](const QString& f) { folder = f; });
  REQUIRE(waitFor([&] { return folder.has_value(); }));
  CHECK(folder->isEmpty());
}
