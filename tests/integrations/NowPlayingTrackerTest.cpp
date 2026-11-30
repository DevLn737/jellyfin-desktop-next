#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"

#include <jfd/api/JellyfinClient.h>
#include <jfd/integrations/NowPlayingItem.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace jfd::integrations;
using jfd::core::ItemId;
using jfd::test::FakeServer;
using jfd::test::HttpRequest;
using jfd::test::HttpResponse;
using jfd::test::waitFor;

namespace {
  void pause(int ms) {
    waitFor([] { return false; }, ms);
  }

  QByteArray json(const QJsonObject& object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }
  QByteArray json(const QJsonArray& array) { return QJsonDocument(array).toJson(QJsonDocument::Compact); }

  QJsonObject item(const QString& id, const QString& type, const QString& name) {
    return {{QStringLiteral("Id"), id}, {QStringLiteral("Type"), type}, {QStringLiteral("Name"), name}};
  }

  int count(const FakeServer& server, const QString& path) {
    int n = 0;
    for (const HttpRequest& request : server.requests())
      if (request.path == path) ++n;
    return n;
  }

  struct Fixture {
    FakeServer server;
    jfd::api::JellyfinClient client{jfd::api::ClientIdentity{}};
    MediaSessionBridge bridge{[](jfd::core::SessionInput) {}};
    NowPlayingTracker tracker{client, bridge};

    explicit Fixture(FakeServer::Handler handler) : server(std::move(handler)) {
      client.setServerUrl(server.url());
      client.setSession(QStringLiteral("token"), QStringLiteral("alice"));
    }
    bool hasDetailsFor(const char* id) {
      return tracker.details() && tracker.details()->item == ItemId(id);
    }
  };
} // namespace

TEST_CASE("A late reply for an item that no longer plays is dropped") {
  Fixture f([](const HttpRequest& request) -> HttpResponse {
    if (request.path == QStringLiteral("/Items/movieA"))
      return {200, json(item(QStringLiteral("movieA"), QStringLiteral("Movie"), QStringLiteral("A"))), "application/json", 400};
    if (request.path == QStringLiteral("/Items/episodeB"))
      return {200, json(item(QStringLiteral("episodeB"), QStringLiteral("Episode"), QStringLiteral("B")))};
    return {404, {}};
  });
  f.tracker.follow(QStringLiteral("movieA"));
  f.tracker.follow(QStringLiteral("episodeB"));
  REQUIRE(waitFor([&] { return f.hasDetailsFor("episodeB"); }));
  // A's answer comes later and must not replace B's details.
  REQUIRE(waitFor([&] { return count(f.server, QStringLiteral("/Items/movieA")) == 1; }));
  pause(700);
  CHECK(f.hasDetailsFor("episodeB"));
  CHECK(f.tracker.details()->kind == PresenceInfo::Kind::Episode);
}

TEST_CASE("A failed request is tried again later") {
  int calls = 0;
  Fixture f([&calls](const HttpRequest& request) -> HttpResponse {
    if (request.path != QStringLiteral("/Items/movie1")) return {404, {}};
    if (++calls == 1) return {500, {}};
    return {200, json(item(QStringLiteral("movie1"), QStringLiteral("Movie"), QStringLiteral("Film")))};
  });
  f.tracker.setRetryDelay(50);
  f.tracker.follow(QStringLiteral("movie1"));
  REQUIRE(waitFor([&] { return f.hasDetailsFor("movie1"); }));
  CHECK(calls == 2);
}

TEST_CASE("What Discord needs is asked for only while it is on, also when turned on mid-play") {
  Fixture f([](const HttpRequest& request) -> HttpResponse {
    if (request.path == QStringLiteral("/Items/episode1")) {
      QJsonObject episode = item(QStringLiteral("episode1"), QStringLiteral("Episode"), QStringLiteral("Pilot"));
      episode.insert(QStringLiteral("SeriesId"), QStringLiteral("series1"));
      episode.insert(QStringLiteral("SeasonId"), QStringLiteral("season1"));
      return {200, json(episode)};
    }
    if (request.path == QStringLiteral("/Items/season1")) {
      QJsonObject season = item(QStringLiteral("season1"), QStringLiteral("Season"), QStringLiteral("Season 1"));
      season.insert(QStringLiteral("ChildCount"), 12);
      return {200, json(season)};
    }
    if (request.path == QStringLiteral("/MediaSegments/episode1"))
      return {200, json(QJsonObject{{QStringLiteral("Items"),
                                     QJsonArray{QJsonObject{{QStringLiteral("Type"), QStringLiteral("Intro")},
                                                            {QStringLiteral("StartTicks"), 0},
                                                            {QStringLiteral("EndTicks"), 900'000'000}}}}})};
    if (request.path == QStringLiteral("/Items/series1")) {
      QJsonObject series = item(QStringLiteral("series1"), QStringLiteral("Series"), QStringLiteral("Show"));
      series.insert(QStringLiteral("ProviderIds"), QJsonObject{{QStringLiteral("Imdb"), QStringLiteral("tt0903747")}});
      return {200, json(series)};
    }
    if (request.path == QStringLiteral("/Items/episode1/Ancestors"))
      return {200, json(QJsonArray{item(QStringLiteral("shows"), QStringLiteral("CollectionFolder"), QStringLiteral("Shows"))})};
    if (request.path == QStringLiteral("/Items/series1/RemoteImages"))
      return {200, json(QJsonObject{{QStringLiteral("Images"),
                                     QJsonArray{QJsonObject{{QStringLiteral("Url"), QStringLiteral("https://image.tmdb.org/p.jpg")}}}}})};
    return {404, {}};
  });
  f.tracker.setPresence(false, false);
  f.tracker.follow(QStringLiteral("episode1"));
  REQUIRE(waitFor([&] { return f.hasDetailsFor("episode1"); }));
  pause(100);
  CHECK(count(f.server, QStringLiteral("/Items/episode1/Ancestors")) == 0);
  CHECK(count(f.server, QStringLiteral("/MediaSegments/episode1")) == 0);
  CHECK(count(f.server, QStringLiteral("/Items/season1")) == 0);
  CHECK_FALSE(f.tracker.details()->librariesKnown);

  f.tracker.setPresence(true, false);
  REQUIRE(waitFor([&] { return f.tracker.details()->librariesKnown && !f.tracker.details()->links.isEmpty(); }));
  CHECK(f.tracker.details()->libraryIds == QStringList{QStringLiteral("shows")});
  CHECK(f.tracker.details()->links[0].label == QStringLiteral("IMDb"));
  // The season's size and the segments, for the card.
  REQUIRE(waitFor([&] { return f.tracker.details()->seasonEpisodeCount == 12 && !f.tracker.details()->segments.isEmpty(); }));
  CHECK(f.tracker.details()->segments[0] == PresencePart{0, 90'000, QStringLiteral("Intro"), {}});
  CHECK(count(f.server, QStringLiteral("/Items/series1/RemoteImages")) == 0);

  f.tracker.setPresence(true, true);
  REQUIRE(waitFor([&] { return f.tracker.details()->externalPoster.isValid(); }));
  CHECK(f.tracker.details()->externalPoster == QUrl(QStringLiteral("https://image.tmdb.org/p.jpg")));
  // Asked once each.
  f.tracker.setPresence(true, true);
  pause(100);
  CHECK(count(f.server, QStringLiteral("/Items/episode1/Ancestors")) == 1);
  CHECK(count(f.server, QStringLiteral("/Items/series1/RemoteImages")) == 1);
}

TEST_CASE("A late library answer for another item does not reach the item that plays") {
  Fixture f([](const HttpRequest& request) -> HttpResponse {
    if (request.path == QStringLiteral("/Items/movieA"))
      return {200, json(item(QStringLiteral("movieA"), QStringLiteral("Movie"), QStringLiteral("A")))};
    if (request.path == QStringLiteral("/Items/movieB"))
      return {200, json(item(QStringLiteral("movieB"), QStringLiteral("Movie"), QStringLiteral("B")))};
    if (request.path == QStringLiteral("/Items/movieA/Ancestors"))
      return {200, json(QJsonArray{item(QStringLiteral("films"), QStringLiteral("CollectionFolder"), QStringLiteral("Films"))}),
              "application/json", 400};
    return {404, {}};
  });
  f.tracker.setPresence(true, false);
  f.tracker.follow(QStringLiteral("movieA"));
  REQUIRE(waitFor([&] { return count(f.server, QStringLiteral("/Items/movieA/Ancestors")) == 1; }));
  f.tracker.follow(QStringLiteral("movieB"));
  REQUIRE(waitFor([&] { return f.hasDetailsFor("movieB"); }));
  pause(700);
  CHECK_FALSE(f.tracker.details()->libraryIds.contains(QStringLiteral("films")));
}

TEST_CASE("A live channel is asked again when its programme ends") {
  int calls = 0;
  Fixture f([&calls](const HttpRequest& request) -> HttpResponse {
    if (request.path != QStringLiteral("/Items/channel1")) return {404, {}};
    ++calls;
    QJsonObject channel = item(QStringLiteral("channel1"), QStringLiteral("TvChannel"), QStringLiteral("One"));
    channel.insert(QStringLiteral("CurrentProgram"),
                   QJsonObject{{QStringLiteral("Name"), calls == 1 ? QStringLiteral("News") : QStringLiteral("Weather")},
                               // Already over: asked again after the shortest wait.
                               {QStringLiteral("EndDate"), QStringLiteral("2020-01-01T10:00:00.0000000Z")}});
    return {200, json(channel)};
  });
  f.tracker.setProgramCheckDelay(50);
  f.tracker.follow(QStringLiteral("channel1"));
  REQUIRE(waitFor([&] { return f.hasDetailsFor("channel1"); }));
  CHECK(f.tracker.details()->programEnd.isValid());
  REQUIRE(waitFor([&] { return f.tracker.details()->program == QStringLiteral("Weather"); }));
}
