// The key screens on a demo catalogue served by an in-process server, for
// screenshots of the look (home with its banner, a series, a film, a
// library) and checks that the new parts show up: the banner with its
// items, the logo in place of the title, the search field over it.
//
// The pictures are drawn here (gradients, shapes and the title), so the
// screens look like a real library without any third-party artwork.
//
// JFD_UI_SCREENSHOTS=<dir> saves a screenshot of each screen at 1280x800,
// 1600x900 (the mockups' size) and 1920x1080 (and 860x700 for the narrow
// layout).

#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"

#include <jfd/api/JellyfinClient.h>
#include <jfd/integrations/IntegrationsSettings.h>
#include <jfd/library/HomeModel.h>
#include <jfd/platform/CredentialStore.h>
#include <jfd/account/Account.h>
#include <jfd/ui/LibraryScreens.h>
#include <jfd/ui/LibraryUi.h>
#include <jfd/settings/CommonSections.h>
#include <jfd/settings/Settings.h>
#include <jfd/ui/InputRouter.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/SettingsModel.h>
#include <jfd/ui/ThemePalette.h>

#include <QBuffer>
#include <QDir>
#include <QWheelEvent>
#include <QFile>
#include <QSet>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QKeyEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTest>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtQml/qqmlextensionplugin.h>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <qpa/qwindowsysteminterface.h>

#include <atomic>
#include <cmath>
#include <functional>

Q_IMPORT_QML_PLUGIN(Jfd_Ui_ThemePlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ShellPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_LibraryPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_SettingsPlugin)

using namespace jfd;
using jfd::test::waitFor;

namespace {

  constexpr int Timeout = 20000;
  constexpr qint64 TicksPerMinute = 600'000'000;

  // --- The catalogue ----------------------------------------------------------

  struct Title {
    QString id;
    QString name;
    QString type; // "Movie" or "Series"
    QString library;
    int year;
    QStringList genres;
    QString rating;
    double stars;
    int minutes;
    int hue;
    bool logo;
    QString overview;
  };

  const QList<Title>& titles() {
    static const QList<Title> list{
        {QStringLiteral("s1"), QStringLiteral("Хроники маяка"), QStringLiteral("Series"), QStringLiteral("tv"), 2023,
         {QStringLiteral("Драма"), QStringLiteral("Мистика")}, QStringLiteral("16+"), 7.9, 48, 200, true,
         QStringLiteral("Смотритель маяка на северном острове находит журнал, который пишет сам себя. Каждая запись "
                        "предсказывает шторм, и каждый шторм приносит на берег кого-то из прошлого.")},
        {QStringLiteral("s2"), QStringLiteral("Сигнал из глубины"), QStringLiteral("Series"), QStringLiteral("tv"), 2021,
         {QStringLiteral("Фантастика")}, QStringLiteral("12+"), 7.2, 42, 170, false,
         QStringLiteral("Экипаж подводной станции принимает сигнал, которого не может быть.")},
        {QStringLiteral("s3"), QStringLiteral("Город после дождя"), QStringLiteral("Series"), QStringLiteral("tv"), 2024,
         {QStringLiteral("Детектив")}, QStringLiteral("18+"), 8.1, 55, 260, true,
         QStringLiteral("Следователь возвращается в родной город, где за одну ночь исчезли все часы.")},
        {QStringLiteral("m1"), QStringLiteral("Северный ветер"), QStringLiteral("Movie"), QStringLiteral("movies"), 2024,
         {QStringLiteral("Приключения"), QStringLiteral("Драма")}, QStringLiteral("12+"), 7.6, 124, 190, true,
         QStringLiteral("Два брата идут через тундру, чтобы вернуть отцовский компас, и узнают, куда он на самом деле "
                        "показывал все эти годы.")},
        {QStringLiteral("m2"), QStringLiteral("Стеклянный сад"), QStringLiteral("Movie"), QStringLiteral("movies"), 2022,
         {QStringLiteral("Мелодрама")}, QStringLiteral("16+"), 6.9, 108, 320, false,
         QStringLiteral("Оранжерея на крыше старого дома хранит письма тех, кто когда-то здесь жил.")},
        {QStringLiteral("m3"), QStringLiteral("Последний рейс"), QStringLiteral("Movie"), QStringLiteral("movies"), 2019,
         {QStringLiteral("Триллер")}, QStringLiteral("18+"), 7.0, 97, 20, true,
         QStringLiteral("Ночной поезд, шесть пассажиров и одна станция, которой нет на карте.")},
        {QStringLiteral("m4"), QStringLiteral("Тихая гавань"), QStringLiteral("Movie"), QStringLiteral("movies"), 2023,
         {QStringLiteral("Комедия")}, QStringLiteral("6+"), 6.5, 92, 140, false,
         QStringLiteral("Рыбацкий посёлок готовится к приезду проверки и придумывает себе достопримечательность.")},
        {QStringLiteral("m5"), QStringLiteral("Ночной экспресс"), QStringLiteral("Movie"), QStringLiteral("movies"), 2020,
         {QStringLiteral("Боевик")}, QStringLiteral("16+"), 6.8, 115, 230, false,
         QStringLiteral("Курьер должен доставить посылку до рассвета, не открывая её.")},
        {QStringLiteral("m6"), QStringLiteral("Карта звёзд"), QStringLiteral("Movie"), QStringLiteral("movies"), 2021,
         {QStringLiteral("Фантастика")}, QStringLiteral("12+"), 7.4, 131, 250, true,
         QStringLiteral("Астроном-любитель находит на старой карте звезду, которая появилась только вчера.")},
        {QStringLiteral("m7"), QStringLiteral("Медный лес"), QStringLiteral("Movie"), QStringLiteral("movies"), 2018,
         {QStringLiteral("Фэнтези")}, QStringLiteral("12+"), 7.1, 101, 35, false,
         QStringLiteral("Осенью деревья в лесу звенят, и каждый звон кому-то что-то обещает.")},
    };
    return list;
  }

  // Titles outside the libraries, reached by their pages only: w1 is a
  // daily show whose one season has 600 episodes.
  const QList<Title>& hiddenTitles() {
    static const QList<Title> list{
        {QStringLiteral("w1"), QStringLiteral("Утренний эфир"), QStringLiteral("Series"), QString(), 2024,
         {QStringLiteral("Ток-шоу")}, QStringLiteral("12+"), 6.4, 24, 30, false,
         QStringLiteral("Каждое утро в студии новые гости, новости и погода.")},
    };
    return list;
  }

  // Every title, those in the libraries first.
  const QList<Title>& allTitles() {
    static const QList<Title> list = titles() + hiddenTitles();
    return list;
  }

  const Title* titleById(const QString& id) {
    for (const Title& t : allTitles())
      if (t.id == id) return &t;
    return nullptr;
  }

  constexpr int LongSeason = 600;
  // Its first 30 episodes are watched, so it opens at the range 25-48.
  constexpr int LongSeasonWatched = 30;
  // Stills of the long season asked of the server.
  std::atomic<int> longSeasonStills{0};

  const QStringList& episodeNames() {
    static const QStringList names{QStringLiteral("Журнал"),        QStringLiteral("Первый шторм"),
                                   QStringLiteral("Новый жилец"),    QStringLiteral("Огни на воде"),
                                   QStringLiteral("Гость с берега"), QStringLiteral("Полный штиль"),
                                   QStringLiteral("Туман"),          QStringLiteral("Последняя запись")};
    return names;
  }

  // Series s1 has two seasons of 8; the others one season of 6.
  int seasonsOf(const QString& seriesId) { return seriesId == QLatin1String("s1") ? 2 : 1; }
  int episodesIn(const QString& seriesId) {
    if (seriesId == QLatin1String("w1")) return LongSeason;
    return seriesId == QLatin1String("s1") ? 8 : 6;
  }

  // "Continue watching": s1 S1E3 at 12:40 of 48 min; m1 at 40 min.
  constexpr qint64 ResumeEpisodeTicks = 12 * TicksPerMinute + 40 * 10'000'000LL;
  constexpr qint64 ResumeMovieTicks = 40 * TicksPerMinute;

  QJsonObject userData(bool played, qint64 position, bool favorite, std::optional<int> unplayed = {}) {
    QJsonObject data{{QStringLiteral("Played"), played},
                     {QStringLiteral("PlaybackPositionTicks"), position},
                     {QStringLiteral("IsFavorite"), favorite}};
    if (unplayed) data.insert(QStringLiteral("UnplayedItemCount"), *unplayed);
    return data;
  }

  QJsonObject titleJson(const Title& t) {
    QJsonObject tags{{QStringLiteral("Primary"), QStringLiteral("p")}};
    if (t.logo) tags.insert(QStringLiteral("Logo"), QStringLiteral("l"));
    const bool series = t.type == QLatin1String("Series");
    QJsonObject o{{QStringLiteral("Id"), t.id},
                  {QStringLiteral("Name"), t.name},
                  {QStringLiteral("Type"), t.type},
                  {QStringLiteral("IsFolder"), series},
                  {QStringLiteral("ProductionYear"), t.year},
                  {QStringLiteral("Genres"), QJsonArray::fromStringList(t.genres)},
                  {QStringLiteral("OfficialRating"), t.rating},
                  {QStringLiteral("CommunityRating"), t.stars},
                  {QStringLiteral("Overview"), t.overview},
                  {QStringLiteral("ImageTags"), tags},
                  {QStringLiteral("BackdropImageTags"), QJsonArray{QStringLiteral("b")}},
                  {QStringLiteral("PrimaryImageAspectRatio"), 0.6667}};
    // People, studio and streams, as a detail page asks for them.
    const QStringList cast{QStringLiteral("Анна Северова"), QStringLiteral("Илья Громов"),
                           QStringLiteral("Мария Лесная"), QStringLiteral("Олег Тихонов"),
                           QStringLiteral("Вера Ключ"), QStringLiteral("Пётр Ветров")};
    const QStringList roles{QStringLiteral("Смотритель"), QStringLiteral("Капитан"), QStringLiteral("Врач"),
                            QStringLiteral("Рыбак"), QStringLiteral("Почтальон"), QStringLiteral("Гость")};
    QJsonArray people;
    for (int i = 0; i < cast.size(); ++i)
      people.append(QJsonObject{{QStringLiteral("Id"), QStringLiteral("p%1").arg(i)},
                                {QStringLiteral("Name"), cast[i]},
                                {QStringLiteral("Role"), roles[i]},
                                {QStringLiteral("Type"), QStringLiteral("Actor")},
                                {QStringLiteral("PrimaryImageTag"), QStringLiteral("p")}});
    people.append(QJsonObject{{QStringLiteral("Id"), QStringLiteral("p9")},
                              {QStringLiteral("Name"), QStringLiteral("Дарья Маяк")},
                              {QStringLiteral("Type"), QStringLiteral("Director")}});
    o.insert(QStringLiteral("People"), people);
    o.insert(QStringLiteral("Studios"), QJsonArray{QJsonObject{{QStringLiteral("Name"), QStringLiteral("Северная студия")}}});
    // Pages on other sites: s1 as an anime, m1 as a film.
    if (t.id == QLatin1String("s1"))
      o.insert(QStringLiteral("ProviderIds"),
               QJsonObject{{QStringLiteral("Shikimori"), QStringLiteral("5114")}, {QStringLiteral("AniDB"), QStringLiteral("6107")},
                           {QStringLiteral("Tvdb"), QStringLiteral("85249")}, {QStringLiteral("Imdb"), QStringLiteral("tt1355642")}});
    else if (t.id == QLatin1String("m1"))
      o.insert(QStringLiteral("ProviderIds"),
               QJsonObject{{QStringLiteral("Tmdb"), QStringLiteral("603")}, {QStringLiteral("Imdb"), QStringLiteral("tt0133093")}});
    if (!series)
      o.insert(QStringLiteral("MediaStreams"),
               QJsonArray{QJsonObject{{QStringLiteral("Type"), QStringLiteral("Video")}, {QStringLiteral("Codec"), QStringLiteral("hevc")},
                                      {QStringLiteral("Width"), 1920}, {QStringLiteral("Height"), 804}},
                          QJsonObject{{QStringLiteral("Type"), QStringLiteral("Audio")}, {QStringLiteral("Language"), QStringLiteral("rus")},
                                      {QStringLiteral("Channels"), 6}},
                          QJsonObject{{QStringLiteral("Type"), QStringLiteral("Audio")}, {QStringLiteral("Language"), QStringLiteral("eng")},
                                      {QStringLiteral("Channels"), 2}},
                          QJsonObject{{QStringLiteral("Type"), QStringLiteral("Subtitle")}, {QStringLiteral("Language"), QStringLiteral("rus")}},
                          QJsonObject{{QStringLiteral("Type"), QStringLiteral("Subtitle")}, {QStringLiteral("Language"), QStringLiteral("eng")}}});
    else
      o.insert(QStringLiteral("RecursiveItemCount"), seasonsOf(t.id) * episodesIn(t.id));
    if (!series) {
      o.insert(QStringLiteral("RunTimeTicks"), t.minutes * TicksPerMinute);
      o.insert(QStringLiteral("MediaType"), QStringLiteral("Video"));
    } else {
      o.insert(QStringLiteral("ChildCount"), seasonsOf(t.id));
      o.insert(QStringLiteral("Status"), QStringLiteral("Continuing"));
    }
    const qint64 position = t.id == QLatin1String("m1") ? ResumeMovieTicks : 0;
    o.insert(QStringLiteral("UserData"),
             userData(t.id == QLatin1String("m4"), position, t.id == QLatin1String("s3"),
                      series ? std::optional<int>(t.id == QLatin1String("s1") ? 14 : episodesIn(t.id)) : std::nullopt));
    return o;
  }

  QString episodeId(const QString& seriesId, int season, int episode) {
    return QStringLiteral("%1e%2x%3").arg(seriesId).arg(season).arg(episode);
  }

  QJsonObject episodeJson(const Title& series, int season, int episode) {
    const QString id = episodeId(series.id, season, episode);
    const bool s1 = series.id == QLatin1String("s1");
    // s1: season 1 episodes 1-2 watched, 3 in progress.
    const bool played = (s1 && season == 1 && episode < 3) ||
                        (series.id == QLatin1String("w1") && episode <= LongSeasonWatched);
    const qint64 position = s1 && season == 1 && episode == 3 ? ResumeEpisodeTicks : 0;
    QJsonObject o{{QStringLiteral("Id"), id},
                  {QStringLiteral("Name"), episodeNames().value((episode - 1 + (season - 1) * 3) % episodeNames().size())},
                  {QStringLiteral("Type"), QStringLiteral("Episode")},
                  {QStringLiteral("MediaType"), QStringLiteral("Video")},
                  {QStringLiteral("SeriesId"), series.id},
                  {QStringLiteral("SeriesName"), series.name},
                  {QStringLiteral("SeasonId"), QStringLiteral("%1s%2").arg(series.id).arg(season)},
                  {QStringLiteral("SeasonName"), QStringLiteral("Сезон %1").arg(season)},
                  {QStringLiteral("IndexNumber"), episode},
                  {QStringLiteral("ParentIndexNumber"), season},
                  {QStringLiteral("ProductionYear"), series.year},
                  {QStringLiteral("RunTimeTicks"), series.minutes * TicksPerMinute},
                  {QStringLiteral("Overview"),
                   QStringLiteral("Шторм приходит раньше, чем обещал журнал, и на берегу появляются следы.")},
                  {QStringLiteral("ImageTags"), QJsonObject{{QStringLiteral("Primary"), QStringLiteral("p")}}},
                  {QStringLiteral("ParentBackdropItemId"), series.id},
                  {QStringLiteral("ParentBackdropImageTags"), QJsonArray{QStringLiteral("b")}},
                  {QStringLiteral("UserData"), userData(played, position, false)}};
    if (series.logo) {
      o.insert(QStringLiteral("ParentLogoItemId"), series.id);
      o.insert(QStringLiteral("ParentLogoImageTag"), QStringLiteral("l"));
    }
    return o;
  }

  QJsonObject seasonJson(const Title& series, int season) {
    return {{QStringLiteral("Id"), QStringLiteral("%1s%2").arg(series.id).arg(season)},
            // Servers name seasons every which way; the tabs use the number.
            {QStringLiteral("Name"), season == 2 ? QStringLiteral("%1 [ТВ-2]").arg(series.name)
                                                 : QStringLiteral("Сезон %1").arg(season)},
            {QStringLiteral("Type"), QStringLiteral("Season")},
            {QStringLiteral("IsFolder"), true},
            {QStringLiteral("SeriesId"), series.id},
            {QStringLiteral("SeriesName"), series.name},
            {QStringLiteral("IndexNumber"), season},
            {QStringLiteral("ImageTags"), QJsonObject{{QStringLiteral("Primary"), QStringLiteral("p")}}},
            {QStringLiteral("UserData"), userData(false, 0, false, episodesIn(series.id))}};
  }

  // Finds any item by id: a title, a season or an episode.
  std::optional<QJsonObject> itemById(const QString& id) {
    if (const Title* t = titleById(id)) return titleJson(*t);
    for (const Title& t : allTitles()) {
      if (t.type != QLatin1String("Series") || !id.startsWith(t.id)) continue;
      for (int s = 1; s <= seasonsOf(t.id); ++s) {
        if (id == QStringLiteral("%1s%2").arg(t.id).arg(s)) return seasonJson(t, s);
        for (int e = 1; e <= episodesIn(t.id); ++e)
          if (id == episodeId(t.id, s, e)) return episodeJson(t, s, e);
      }
    }
    return std::nullopt;
  }

  // --- Pictures ---------------------------------------------------------------

  QByteArray encode(const QImage& image, const char* format) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format, format == QByteArrayLiteral("JPEG") ? 85 : -1);
    return bytes;
  }

  // A landscape scene: sky gradient, a large soft sun or moon and layered
  // hills, all in the title's hue.
  QImage scene(int width, int height, int hue, size_t seed) {
    QImage image(width, height, QImage::Format_RGB32);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, height);
    sky.setColorAt(0, QColor::fromHsv(hue, 120, 70));
    sky.setColorAt(0.6, QColor::fromHsv((hue + 20) % 360, 90, 150));
    sky.setColorAt(1, QColor::fromHsv((hue + 40) % 360, 60, 190));
    p.fillRect(image.rect(), sky);
    QRandomGenerator random(static_cast<quint32>(seed));
    const double cx = width * (0.55 + 0.3 * random.generateDouble());
    const double cy = height * (0.25 + 0.15 * random.generateDouble());
    QRadialGradient glow(cx, cy, height * 0.45);
    glow.setColorAt(0, QColor(255, 240, 220, 200));
    glow.setColorAt(0.15, QColor(255, 230, 200, 120));
    glow.setColorAt(1, QColor(255, 255, 255, 0));
    p.fillRect(image.rect(), glow);
    for (int layer = 0; layer < 4; ++layer) {
      QPainterPath hills;
      const double base = height * (0.55 + 0.11 * layer);
      hills.moveTo(0, height);
      hills.lineTo(0, base);
      const double phase = random.generateDouble() * 6.28;
      for (int x = 0; x <= width; x += width / 40) {
        const double y = base - height * 0.08 * std::sin(phase + x * (2.0 + layer) / width * 3.14) -
                         height * 0.03 * std::sin(phase * 2 + x * 9.0 / width);
        hills.lineTo(x, y);
      }
      hills.lineTo(width, height);
      hills.closeSubpath();
      p.fillPath(hills, QColor::fromHsv((hue + 10 * layer) % 360, 110 + 20 * layer, 110 - 22 * layer));
    }
    return image;
  }

  QImage poster(const Title& t) {
    QImage image = scene(400, 600, t.hue, qHash(t.id));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient shade(0, 360, 0, 600);
    shade.setColorAt(0, QColor(0, 0, 0, 0));
    shade.setColorAt(1, QColor(0, 0, 0, 170));
    p.fillRect(0, 360, 400, 240, shade);
    QFont font(QStringLiteral("DejaVu Serif"), 34, QFont::Bold);
    p.setFont(font);
    p.setPen(QColor(250, 245, 235));
    p.drawText(QRect(24, 380, 352, 200), Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap, t.name);
    return image;
  }

  QImage logo(const Title& t) {
    QFont font(QStringLiteral("DejaVu Serif"), 64, QFont::Black);
    font.setLetterSpacing(QFont::PercentageSpacing, 104);
    font.setCapitalization(QFont::AllUppercase);
    QImage image(1000, 320, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font);
    QPainterPath text;
    const QStringList words = t.name.split(QLatin1Char(' '));
    // Two lines for a long title.
    const QString first = words.size() > 1 ? words.mid(0, (words.size() + 1) / 2).join(QLatin1Char(' ')) : t.name;
    const QString second = words.size() > 1 ? words.mid((words.size() + 1) / 2).join(QLatin1Char(' ')) : QString();
    text.addText(10, 120, font, first.toUpper());
    if (!second.isEmpty()) text.addText(10, 230, font, second.toUpper());
    QLinearGradient fill(0, 40, 0, 240);
    fill.setColorAt(0, QColor(255, 250, 240));
    fill.setColorAt(1, QColor::fromHsv(t.hue, 40, 225));
    p.fillPath(text, fill);
    p.end();
    const QRect used = text.boundingRect().toAlignedRect().adjusted(-6, -6, 6, 6).intersected(image.rect());
    return image.copy(used);
  }

  QImage episodeThumb(const QString& seriesId, int season, int episode) {
    const Title* t = titleById(seriesId);
    return scene(640, 360, ((t ? t->hue : 200) + episode * 6) % 360, qHash(episodeId(seriesId, season, episode)));
  }

  test::HttpResponse image(const QString& path) {
    // Items/<id>/Images/<type>[/<index>]
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const QString id = parts.value(1);
    const QString type = parts.value(3);
    if (id.startsWith(QLatin1String("w1e"))) ++longSeasonStills;
    static QHash<QString, QByteArray> cache;
    const QString key = id + QLatin1Char('/') + type;
    if (cache.contains(key)) return {200, cache.value(key), type == QLatin1String("Logo") ? "image/png" : "image/jpeg"};
    QByteArray bytes;
    const Title* t = titleById(id);
    if (type == QLatin1String("Logo") && t != nullptr) {
      bytes = encode(logo(*t), "PNG");
    } else if (type == QLatin1String("Backdrop") && t != nullptr) {
      bytes = encode(scene(1920, 1080, t->hue, qHash(t->id) + 7), "JPEG");
    } else if (t != nullptr) {
      bytes = encode(poster(*t), "JPEG");
    } else {
      // A season (poster of its series) or an episode (a still).
      for (const Title& series : allTitles()) {
        if (!id.startsWith(series.id)) continue;
        const qsizetype e = id.indexOf(QLatin1Char('e'), series.id.size());
        if (e > 0) {
          const QStringList se = id.mid(e + 1).split(QLatin1Char('x'));
          bytes = encode(episodeThumb(series.id, se.value(0).toInt(), se.value(1).toInt()), "JPEG");
        } else {
          bytes = encode(poster(series), "JPEG");
        }
        break;
      }
    }
    // A person: a soft portrait silhouette.
    if (bytes.isEmpty() && id.size() == 2 && id.startsWith(QLatin1Char('p'))) {
      const int n = id.mid(1).toInt();
      QImage picture(240, 240, QImage::Format_RGB32);
      QPainter p(&picture);
      p.setRenderHint(QPainter::Antialiasing);
      QLinearGradient back(0, 0, 0, 240);
      back.setColorAt(0, QColor::fromHsv((n * 47 + 180) % 360, 70, 120));
      back.setColorAt(1, QColor::fromHsv((n * 47 + 200) % 360, 90, 60));
      p.fillRect(picture.rect(), back);
      p.setPen(Qt::NoPen);
      p.setBrush(QColor::fromHsv((n * 31 + 20) % 360, 40, 200));
      p.drawEllipse(QPointF(120, 100), 46, 54);
      p.drawEllipse(QPointF(120, 250), 95, 80);
      p.end();
      bytes = encode(picture, "JPEG");
    }
    // A library: a scene with its name.
    if (bytes.isEmpty() && (id == QLatin1String("movies") || id == QLatin1String("tv"))) {
      QImage picture = scene(640, 360, id == QLatin1String("tv") ? 215 : 280, qHash(id));
      QPainter p(&picture);
      p.setRenderHint(QPainter::Antialiasing);
      p.fillRect(picture.rect(), QColor(0, 0, 0, 90));
      p.setFont(QFont(QStringLiteral("DejaVu Sans"), 40, QFont::Bold));
      p.setPen(Qt::white);
      p.drawText(picture.rect(), Qt::AlignCenter, id == QLatin1String("tv") ? QStringLiteral("Сериалы") : QStringLiteral("Фильмы"));
      p.end();
      bytes = encode(picture, "JPEG");
    }
    if (bytes.isEmpty()) return {404, {}};
    cache.insert(key, bytes);
    return {200, bytes, type == QLatin1String("Logo") ? "image/png" : "image/jpeg"};
  }

  // --- The server -------------------------------------------------------------

  test::HttpResponse json(const QJsonValue& value) {
    const QByteArray body = value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                                            : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    return test::HttpResponse{200, body, "application/json", 0};
  }

  test::HttpResponse page(const QJsonArray& items) {
    return json(QJsonObject{{QStringLiteral("Items"), items},
                            {QStringLiteral("TotalRecordCount"), items.size()},
                            {QStringLiteral("StartIndex"), 0}});
  }

  QJsonArray titlesIn(const QString& library) {
    QJsonArray out;
    for (const Title& t : titles())
      if (t.library == library) out.append(titleJson(t));
    return out;
  }

  // A query value, whatever the case of its name.
  QString queryValue(const test::HttpRequest& request, const QString& name) {
    for (const auto& [key, value] : request.query.queryItems())
      if (key.compare(name, Qt::CaseInsensitive) == 0) return value;
    return {};
  }

  // A collections view as well (the Discord page leaves it out).
  bool withCollectionsView = false;

  test::HttpResponse handle(const test::HttpRequest& request) {
    const QString& path = request.path;
    if (path.contains(QLatin1String("/Images/"))) return image(path);
    if (path == QLatin1String("/UserViews")) {
      const auto view = [](const QString& id, const QString& name, const QString& type) {
        return QJsonObject{{QStringLiteral("Id"), id},
                           {QStringLiteral("Name"), name},
                           {QStringLiteral("Type"), QStringLiteral("CollectionFolder")},
                           {QStringLiteral("IsFolder"), true},
                           {QStringLiteral("ImageTags"), QJsonObject{{QStringLiteral("Primary"), QStringLiteral("p")}}},
                           {QStringLiteral("CollectionType"), type},
                           {QStringLiteral("ChildCount"), type == QLatin1String("movies") ? 7 : 3}};
      };
      QJsonArray views{view(QStringLiteral("movies"), QStringLiteral("Фильмы"), QStringLiteral("movies")),
                       view(QStringLiteral("tv"), QStringLiteral("Сериалы"), QStringLiteral("tvshows"))};
      if (withCollectionsView) views.append(view(QStringLiteral("collections"), QStringLiteral("Коллекции"), QStringLiteral("boxsets")));
      return page(views);
    }
    if (path == QLatin1String("/UserItems/Resume")) {
      return page(QJsonArray{episodeJson(*titleById(QStringLiteral("s1")), 1, 3), titleJson(*titleById(QStringLiteral("m1")))});
    }
    if (path == QLatin1String("/Shows/NextUp") && !queryValue(request, QStringLiteral("seriesId")).isEmpty()) {
      const Title* t = titleById(queryValue(request, QStringLiteral("seriesId")));
      return page(t ? QJsonArray{episodeJson(*t, 1, t->id == QLatin1String("s1") ? 3 : 1)} : QJsonArray{});
    }
    if (path == QLatin1String("/Shows/NextUp"))
      return page(QJsonArray{episodeJson(*titleById(QStringLiteral("s3")), 1, 1),
                             episodeJson(*titleById(QStringLiteral("s2")), 1, 1)});
    if (path == QLatin1String("/Items/Latest")) {
      const QString parent = queryValue(request, QStringLiteral("parentId"));
      return json(titlesIn(parent));
    }
    if (path.startsWith(QLatin1String("/Shows/")) && path.endsWith(QLatin1String("/Seasons"))) {
      const Title* t = titleById(path.section(QLatin1Char('/'), 2, 2));
      QJsonArray out;
      if (t)
        for (int s = 1; s <= seasonsOf(t->id); ++s) out.append(seasonJson(*t, s));
      return page(out);
    }
    if (path.startsWith(QLatin1String("/Shows/")) && path.endsWith(QLatin1String("/Episodes"))) {
      const Title* t = titleById(path.section(QLatin1Char('/'), 2, 2));
      const QString seasonId = queryValue(request, QStringLiteral("seasonId"));
      QJsonArray out;
      if (t)
        for (int s = 1; s <= seasonsOf(t->id); ++s) {
          if (!seasonId.isEmpty() && seasonId != QStringLiteral("%1s%2").arg(t->id).arg(s)) continue;
          for (int e = 1; e <= episodesIn(t->id); ++e) out.append(episodeJson(*t, s, e));
        }
      return page(out);
    }
    if (path.endsWith(QLatin1String("/Similar"))) {
      const QString id = path.section(QLatin1Char('/'), 2, 2);
      const Title* t = titleById(id);
      QJsonArray out;
      for (const Title& other : titles())
        if (t && other.id != id && other.type == t->type) out.append(titleJson(other));
      return page(out);
    }
    // A person (p0) in two films and a series; a collection (c1) of three
    // films.
    if (path == QLatin1String("/Items/p0"))
      return json(QJsonObject{{QStringLiteral("Id"), QStringLiteral("p0")},
                              {QStringLiteral("Name"), QStringLiteral("Анна Северова")},
                              {QStringLiteral("Type"), QStringLiteral("Person")},
                              {QStringLiteral("Overview"), QStringLiteral("Актриса театра и кино.")},
                              {QStringLiteral("ImageTags"), QJsonObject{{QStringLiteral("Primary"), QStringLiteral("p")}}},
                              {QStringLiteral("UserData"), userData(false, 0, false)}});
    if (path == QLatin1String("/Items") && !queryValue(request, QStringLiteral("personIds")).isEmpty()) {
      const QString types = queryValue(request, QStringLiteral("includeItemTypes"));
      QJsonArray out;
      if (types.contains(QLatin1String("Movie")))
        for (const char* id : {"m1", "m3"}) out.append(titleJson(*titleById(QLatin1String(id))));
      if (types.contains(QLatin1String("Series"))) out.append(titleJson(*titleById(QStringLiteral("s1"))));
      return page(out);
    }
    if (path == QLatin1String("/Items/c1"))
      return json(QJsonObject{{QStringLiteral("Id"), QStringLiteral("c1")},
                              {QStringLiteral("Name"), QStringLiteral("Северная коллекция")},
                              {QStringLiteral("Type"), QStringLiteral("BoxSet")},
                              {QStringLiteral("IsFolder"), true},
                              {QStringLiteral("Overview"), QStringLiteral("Три фильма о дороге на север.")},
                              {QStringLiteral("ImageTags"), QJsonObject{{QStringLiteral("Primary"), QStringLiteral("p")}}},
                              {QStringLiteral("BackdropImageTags"), QJsonArray{QStringLiteral("b")}},
                              {QStringLiteral("UserData"), userData(false, 0, false)}});
    if (path == QLatin1String("/Items") && queryValue(request, QStringLiteral("parentId")) == QLatin1String("c1")) {
      QJsonArray out;
      for (const char* id : {"m1", "m3", "m6"}) out.append(titleJson(*titleById(QLatin1String(id))));
      return page(out);
    }
    if (path.startsWith(QLatin1String("/Items/")) && path.count(QLatin1Char('/')) == 2) {
      const QString id = path.section(QLatin1Char('/'), 2, 2);
      if (id == QLatin1String("Filters"))
        return json(QJsonObject{{QStringLiteral("Genres"), QJsonArray{QStringLiteral("Драма"), QStringLiteral("Приключения")}},
                                {QStringLiteral("Years"), QJsonArray{2024, 2023, 2022}}});
      if (auto found = itemById(id)) return json(*found);
      return {404, {}};
    }
    // Search: every film and series, three episodes and two people ("zz"
    // finds nothing).
    const QString term = queryValue(request, QStringLiteral("searchTerm"));
    if (path == QLatin1String("/Persons")) {
      if (term.startsWith(QLatin1String("zz"))) return page({});
      QJsonArray people;
      for (const QString& name : {QStringLiteral("Анна Северова"), QStringLiteral("Илья Громов")})
        people.append(QJsonObject{{QStringLiteral("Id"), QStringLiteral("p") + QString::number(people.size())},
                                  {QStringLiteral("Name"), name},
                                  {QStringLiteral("Type"), QStringLiteral("Person")},
                                  {QStringLiteral("ImageTags"), QJsonObject{{QStringLiteral("Primary"), QStringLiteral("p")}}}});
      return page(people);
    }
    if (path == QLatin1String("/Items") && !term.isEmpty()) {
      if (term.startsWith(QLatin1String("zz"))) return page({});
      QJsonArray out = titlesIn(QStringLiteral("movies"));
      for (const QJsonValue& v : titlesIn(QStringLiteral("tv"))) out.append(v);
      for (int e = 1; e <= 3; ++e) out.append(episodeJson(*titleById(QStringLiteral("s1")), 1, e));
      return page(out);
    }
    if (path == QLatin1String("/Items")) {
      const QString parent = queryValue(request, QStringLiteral("parentId"));
      if (parent == QLatin1String("movies") || parent == QLatin1String("tv")) return page(titlesIn(parent));
      return page({});
    }
    return page({});
  }

  // An item by object name among the visual children (Repeater delegates
  // have no QObject parent, so findChild does not see them).
  QQuickItem* findItem(QQuickItem* root, const QString& name) {
    if (root == nullptr) return nullptr;
    if (root->objectName() == name) return root;
    for (QQuickItem* child : root->childItems())
      if (QQuickItem* found = findItem(child, name)) return found;
    return nullptr;
  }

  // The first card with quick actions under `root`.
  QQuickItem* findQuickCard(QQuickItem* root) {
    if (root == nullptr) return nullptr;
    if (root->property("quickActions").toBool() && root->isVisible()) return root;
    for (QQuickItem* child : root->childItems())
      if (QQuickItem* found = findQuickCard(child)) return found;
    return nullptr;
  }

  // --- The window -------------------------------------------------------------

  class Showcase {
  public:
    Showcase() : server(handle) {
      // As the app draws text by default (main.cpp); JFD_TEXT_RENDERING=sharp
      // for the system's rasteriser.
      QQuickWindow::setTextRenderType(qgetenv("JFD_TEXT_RENDERING") == "sharp" ? QQuickWindow::NativeTextRendering
                                                                              : QQuickWindow::QtTextRendering);
      account::Account::Config accountConfig;
      ui::LibraryScreens::Config config;
      accountConfig.identity.version = QStringLiteral("0.0.1");
      accountConfig.identity.device = QStringLiteral("showcase");
      accountConfig.identity.deviceId = QStringLiteral("jfd-ui-showcase");
      accountConfig.serversFile = m_dir.filePath(QStringLiteral("servers.ini"));
      config.imageDirectory = m_dir.filePath(QStringLiteral("images"));
      accountConfig.tokens = std::make_unique<platform::MemoryCredentialStore>();
      userAccount = std::make_unique<account::Account>(std::move(accountConfig));
      screens = std::make_unique<ui::LibraryScreens>(*userAccount, std::move(config));
      navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
      REQUIRE(navigator != nullptr);
      navigator->setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
      // The settings screen, on the common sections.
      REQUIRE(settings::registerCommonSections(m_registry));
      REQUIRE(integrations::registerIntegrationsSettings(m_registry));
      m_settings = std::make_unique<settings::Settings>(m_registry, m_dir.filePath(QStringLiteral("settings.ini")));
      auto* appSettings = engine.singletonInstance<ui::AppSettings*>("Jfd.Ui.Settings", "AppSettings");
      REQUIRE(appSettings != nullptr);
      appSettings->attach(m_settings.get());
      navigator->registerPage(QStringLiteral("settings"),
                              QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Settings/SettingsPage.qml")));
      // Russian unless JFD_UI_LANG says otherwise (en: the source strings).
      const QString language = qEnvironmentVariable("JFD_UI_LANG", QStringLiteral("ru"));
      if (language != QLatin1String("en")) {
        const QString suffix = QLatin1Char('_') + language + QStringLiteral(".qm");
        for (const QString& file : QDir(QStringLiteral(":/i18n")).entryList({QLatin1Char('*') + suffix}, QDir::Files)) {
          auto* translator = new QTranslator(&m_translations);
          if (translator->load(QStringLiteral(":/i18n/") + file)) QCoreApplication::installTranslator(translator);
        }
        QLocale::setDefault(QLocale(language));
      }
      // The default look, as the application sets it (ThemeInstall).
      for (const char* weight : {"Regular", "Medium", "SemiBold", "Bold", "ExtraBold", "Black"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/Jfd/Ui/Theme/fonts/Nunito-") +
                                          QLatin1String(weight) + QStringLiteral(".ttf"));
      QGuiApplication::setFont(QFont(QStringLiteral("Nunito")));
      QObject* theme = engine.singletonInstance<QObject*>("Jfd.Ui.Theme", "Theme");
      REQUIRE(theme != nullptr);
      theme->setProperty("colors", ui::depthPalette());
      theme->setProperty("radiusOverride", 12);
      theme->setProperty("fontFamilyOverride", QStringLiteral("Nunito"));
      REQUIRE(screens->install(engine, *navigator));
      screens->ui()->setPlayHandler([](const QString&, qint64, const QString&) {});
      api::JellyfinClient& client = screens->client();
      client.setServerUrl(server.url());
      client.setSession(QStringLiteral("token"), QStringLiteral("user"));
      screens->home().reload();
      REQUIRE(waitFor([&] { return screens->home().libraries()->count() == 2; }, Timeout));
      navigator->reset(QStringLiteral("home"));
      engine.loadData(R"(
        import QtQuick
        import Jfd.Ui.Shell
        import Jfd.Ui.Library
        Window {
            width: 1280
            height: 800
            visible: true
            AppShell {
                objectName: "shell"
                anchors.fill: parent
                accountName: "Анна"
                accountDetail: "Дом · jellyfin.local"
                libraries: Library.home ? Library.home.libraries : null
                libraryRoute: (itemId, collectionType) => Library.routeFor(itemId, "CollectionFolder")
                onPaletteRequested: palette.toggle()
            }
            CommandPalette { id: palette; objectName: "palette"; anchors.fill: parent }
            Connections {
                target: CommandRegistry
                function onPaletteRequested() { palette.open() }
            }
        })");
      REQUIRE_FALSE(engine.rootObjects().isEmpty());
      window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
      REQUIRE(window != nullptr);
    }

    QQuickItem* page() const {
      auto* stack = window->findChild<QQuickItem*>(QStringLiteral("pageStack"));
      return stack == nullptr ? nullptr : stack->property("currentItem").value<QQuickItem*>();
    }

    QObject* find(const char* name) const {
      QQuickItem* current = page();
      return current == nullptr ? nullptr : current->findChild<QObject*>(QString::fromLatin1(name));
    }
    // Through the visual tree too, for delegates.
    static QQuickItem* findItem(QQuickItem* item, const QString& name) {
      if (item == nullptr || item->objectName() == name) return item;
      for (QQuickItem* child : item->childItems())
        if (QQuickItem* found = findItem(child, name)) return found;
      return nullptr;
    }
    QQuickItem* item(const char* name) const { return findItem(page(), QString::fromLatin1(name)); }
    settings::Settings& settings() { return *m_settings; }

    void resize(int width, int height) {
      window->resize(width, height);
      window->setProperty("width", width);
      window->setProperty("height", height);
      settle(400);
    }

    static void settle(int ms) {
      waitFor([] { return false; }, ms);
    }

    void screenshot(const QString& name) const {
      const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
      if (dir.isEmpty()) return;
      QDir().mkpath(dir);
      settle(900);
      window->grabWindow().save(dir + QLatin1Char('/') + name + QStringLiteral(".png"));
    }

    ~Showcase() {
      for (auto* translator : m_translations.findChildren<QTranslator*>()) QCoreApplication::removeTranslator(translator);
    }

    QObject m_translations;
    QTemporaryDir m_dir;
    settings::SettingsRegistry m_registry;
    std::unique_ptr<settings::Settings> m_settings;
    test::FakeServer server;
    std::unique_ptr<account::Account> userAccount;
    std::unique_ptr<ui::LibraryScreens> screens;
    QQmlApplicationEngine engine;
    ui::Navigator* navigator = nullptr;
    QQuickWindow* window = nullptr;
  };

} // namespace

TEST_CASE("Home: the banner features what is being watched, then the newest, with logos") {
  Showcase show;
  library::HomeModel& home = show.screens->home();
  REQUIRE(waitFor([&] { return home.featured()->count() == 5; }, Timeout));
  // The episode in progress first, standing for its series' logo.
  const auto* first = home.featured()->entry(0);
  CHECK(first->item.id == episodeId(QStringLiteral("s1"), 1, 3));
  CHECK_FALSE(first->backdropUrl.isEmpty());
  CHECK(first->logoUrl.toString().contains(QStringLiteral("Items/s1/Images/Logo")));
  // Then the film in progress and one next episode, then new items nobody
  // started; a series is not there twice.
  QStringList ids;
  QStringList reasons;
  for (int i = 0; i < home.featured()->count(); ++i) {
    ids.append(home.featured()->entry(i)->item.id);
    reasons.append(home.featured()->entry(i)->featuredReason);
  }
  CHECK(ids.at(1) == QStringLiteral("m1"));
  CHECK(reasons == QStringList{QStringLiteral("resume"), QStringLiteral("resume"), QStringLiteral("nextUp"),
                               QStringLiteral("latest"), QStringLiteral("latest")});
  CHECK_FALSE(ids.contains(QStringLiteral("s1")));
  for (int i = 3; i < home.featured()->count(); ++i) {
    const auto& data = home.featured()->entry(i)->item.userData;
    CHECK_FALSE(data.played);
    CHECK(data.playbackPositionTicks == 0);
  }

  REQUIRE(waitFor([&] { return show.find("homeHero") != nullptr && show.find("homeHero")->property("count").toInt() == 5; }, Timeout));
  QObject* hero = show.find("homeHero");
  CHECK(hero->property("current").toInt() == 0);
  // The rail on the left, the libraries in it.
  CHECK(findItem(show.window->contentItem(), QStringLiteral("navRail")) != nullptr);
  CHECK(waitFor([&] {
    QQuickItem* tv = findItem(show.window->contentItem(), QStringLiteral("lib_tv"));
    return tv != nullptr && tv->isVisible();
  }, Timeout));
  CHECK(waitFor([&] {
    QQuickItem* logo = findItem(findItem(qobject_cast<QQuickItem*>(hero), QStringLiteral("heroSlide_0")),
                                QStringLiteral("titleLogoImage"));
    return logo != nullptr && logo->property("status").toInt() == 1; // Image.Ready
  }, Timeout));
  QQuickItem* slide = findItem(qobject_cast<QQuickItem*>(hero), QStringLiteral("heroSlide_0"));
  QQuickItem* play = findItem(slide, QStringLiteral("heroPlay"));
  REQUIRE(play != nullptr);
  CHECK(play->property("detail").toString() == QStringLiteral("12:40"));

  show.screenshot(QStringLiteral("home-1280"));
  show.resize(1600, 900);
  show.screenshot(QStringLiteral("home-1600"));
  show.resize(1920, 1080);
  show.screenshot(QStringLiteral("home-1920"));
  hero->setProperty("current", 1);
  show.screenshot(QStringLiteral("home-1920-movie"));
  show.resize(860, 700);
  show.screenshot(QStringLiteral("home-860"));
  show.resize(1280, 800);
  hero->setProperty("current", 0);

  // It goes on to the next item by itself (only while the app is active).
  show.window->requestActivate();
  REQUIRE(QTest::qWaitForWindowActive(show.window));
  REQUIRE(waitFor([] { return QGuiApplication::applicationState() == Qt::ApplicationActive; }, Timeout));
  CHECK_FALSE(hero->property("activeFocus").toBool());
  // Not while the pointer rests on the banner (reading it, or reaching for
  // a button): it goes on once the pointer leaves.
  QQuickItem* heroItem = qobject_cast<QQuickItem*>(hero);
  REQUIRE(heroItem != nullptr);
  QObject* heroTimer = hero->findChild<QObject*>(QStringLiteral("heroTimer"));
  REQUIRE(heroTimer != nullptr);
  QTest::mouseMove(show.window, heroItem->mapToScene(QPointF(heroItem->width() / 2, heroItem->height() / 2)).toPoint());
  hero->setProperty("interval", 200);
  CHECK(waitFor([&] { return !heroTimer->property("running").toBool(); }, Timeout));
  QTest::qWait(600);
  CHECK(hero->property("current").toInt() == 0);
  QTest::mouseMove(show.window, QPoint(4, show.window->height() - 4));
  CHECK(waitFor([&] { return hero->property("current").toInt() == 1; }, Timeout));
  hero->setProperty("interval", 8000);
  hero->setProperty("current", 0);

  // A card's quick actions show on focus; the Menu key opens its menu.
  show.resize(1600, 900);
  QQuickItem* resume = findItem(show.page(), QStringLiteral("homeRow_resume"));
  REQUIRE(resume != nullptr);
  QQuickItem* card = nullptr;
  REQUIRE(waitFor([&] { return (card = findQuickCard(resume)) != nullptr; }, Timeout));
  show.find("homeRows")->setProperty("contentY", resume->y() - 120);
  Showcase::settle(300);
  card->forceActiveFocus(Qt::TabFocusReason);
  card->setProperty("focusReason", int(Qt::TabFocusReason));
  QQuickItem* quick = findItem(card, QStringLiteral("quickActions"));
  REQUIRE(quick != nullptr);
  CHECK(waitFor([&] { return quick->opacity() > 0.99; }, Timeout));
  CHECK(findItem(card, QStringLiteral("quickPlay"))->isVisible());
  show.screenshot(QStringLiteral("home-1600-card-focus"));
  QKeyEvent menuKey(QEvent::KeyPress, Qt::Key_Menu, Qt::NoModifier);
  QGuiApplication::sendEvent(show.window, &menuKey);
  QObject* menu = card->findChild<QObject*>(QStringLiteral("cardMenu"));
  REQUIRE(menu != nullptr);
  CHECK(waitFor([&] { return menu->property("opened").toBool(); }, Timeout));
  const QStringList entries = menu->property("entries").toStringList();
  CHECK(entries.contains(QStringLiteral("Перейти к сериалу")));
  CHECK(entries.contains(QStringLiteral("Смотреть с начала")));
  show.screenshot(QStringLiteral("home-1600-card-menu"));
  QMetaObject::invokeMethod(menu, "close");
}

TEST_CASE("Series, film and library pages on the demo catalogue") {
  Showcase show;
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));

  show.navigator->navigate(QStringLiteral("item/s1"));
  CHECK(waitFor([&] {
    QObject* list = show.find("episodes");
    if (list) MESSAGE(list->property("count").toInt());
    return list != nullptr && list->property("count").toInt() == 8;
  }, Timeout));
  // Season tabs by number, whatever the server calls them; the
  // series' pages on other sites, anime first.
  {
    QQuickItem* second = nullptr;
    REQUIRE(waitFor([&] { return (second = findItem(show.page(), QStringLiteral("seasonTab_1"))) != nullptr; }, Timeout));
    const QString expected = QCoreApplication::translate("ItemPage", "Season %1").arg(2);
    CHECK(second->property("label").toString() == expected);
    CHECK(findItem(show.page(), QStringLiteral("seasonTab_0"))->property("label").toString() ==
          QCoreApplication::translate("ItemPage", "Season %1").arg(1));
    QQuickItem* links = findItem(show.page(), QStringLiteral("externalLinks"));
    REQUIRE(links != nullptr);
    CHECK(waitFor([&] { return links->isVisible(); }, Timeout));
    QStringList shown;
    for (const char* site : {"shikimori", "myanimelist", "anilist", "anidb", "tvdb", "tmdb", "imdb"})
      if (findItem(links, QStringLiteral("externalLink_") + QLatin1String(site)) != nullptr) shown << QLatin1String(site);
    CHECK(shown.join(QLatin1Char(',')) == QLatin1String("shikimori,myanimelist,anidb,tvdb,imdb"));
    // Turned off in the settings, a site goes from the open page.
    library::ExternalLinkOptions options;
    options.hidden = {QStringLiteral("tvdb")};
    options.shikimoriDomain = QStringLiteral("rip");
    show.screens->ui()->setLinkOptions(options);
    CHECK(waitFor([&] { return findItem(links, QStringLiteral("externalLink_tvdb")) == nullptr; }, Timeout));
    show.screens->ui()->setLinkOptions({});
  }
  show.screenshot(QStringLiteral("series-1280"));
  show.resize(1600, 900);
  show.screenshot(QStringLiteral("series-1600"));
  // Scrolled to the episodes: four across, with numbers, lengths and
  // watched marks.
  QObject* flick = show.find("itemFlick");
  REQUIRE(flick != nullptr);
  flick->setProperty("contentY", 640);
  show.screenshot(QStringLiteral("series-1600-episodes"));
  flick->setProperty("contentY", 0);
  show.resize(1920, 1080);
  show.screenshot(QStringLiteral("series-1920"));
  // The action row: Play (naming the episode on a series), favorite,
  // watched, download and More; the rest waits in More.
  {
    QQuickItem* play = findItem(show.page(), QStringLiteral("playButton"));
    REQUIRE(play != nullptr);
    // The verb, then the episode and where it resumes: "Resume  S1:E3 · 12:40".
    CHECK(play->property("detail").toString().contains(QStringLiteral(" · ")));
    CHECK(play->property("detail").toString().endsWith(QStringLiteral("12:40")));
    for (const char* gone : {"playFromStartButton", "versionButton", "trailerButton", "playTarget", "itemKind"})
      CHECK(findItem(show.page(), QLatin1String(gone)) == nullptr);
    QQuickItem* watched = findItem(show.page(), QStringLiteral("playedButton"));
    QQuickItem* favorite = findItem(show.page(), QStringLiteral("favoriteButton"));
    REQUIRE(watched != nullptr);
    REQUIRE(favorite != nullptr);
    const bool on = watched->property("on").toBool();
    CHECK(watched->property("toolTipText").toString() ==
          QCoreApplication::translate("ItemPage", on ? "Mark as not watched" : "Mark as watched"));
    QObject* more = show.find("itemMoreMenu");
    REQUIRE(more != nullptr);
    CHECK(more->property("entries").toStringList().contains(QCoreApplication::translate("ItemPage", "Refresh")));
  }

  show.navigator->navigate(QStringLiteral("item/m1"));
  REQUIRE(waitFor([&] {
    QObject* name = show.find("itemName");
    return name != nullptr && !name->property("text").toString().isEmpty();
  }, Timeout));
  show.screenshot(QStringLiteral("movie-1920"));
  {
    // Favorite and watched when on: filled with the accent, not just
    // brighter.
    QQuickItem* favorite = findItem(show.page(), QStringLiteral("favoriteButton"));
    QQuickItem* watched = findItem(show.page(), QStringLiteral("playedButton"));
    REQUIRE(favorite != nullptr);
    REQUIRE(watched != nullptr);
    const QColor off = favorite->property("background").value<QQuickItem*>()->property("color").value<QColor>();
    favorite->setProperty("on", true);
    watched->setProperty("on", true);
    QQuickItem* fill = favorite->property("background").value<QQuickItem*>();
    CHECK(waitFor([&] {
      const QColor now = fill->property("color").value<QColor>();
      return now != off && now.alpha() == 255 && now.saturation() > 60;
    }, Timeout));
    show.screenshot(QStringLiteral("movie-1920-favorite-watched"));
  }

  show.navigator->navigate(QStringLiteral("library/movies"));
  REQUIRE(waitFor([&] {
    QObject* grid = show.find("libraryGrid");
    return grid != nullptr && grid->property("count").toInt() == 7;
  }, Timeout));
  show.screenshot(QStringLiteral("library-1920"));

  // Large cards in a smaller window: the grid scrolls, so the letters show.
  auto* library = show.page()->property("library").value<QObject*>();
  REQUIRE(library != nullptr);
  library->setProperty("density", QStringLiteral("large"));
  show.resize(1280, 800);
  QQuickItem* bar = findItem(show.page(), QStringLiteral("alphabetBar"));
  REQUIRE(bar != nullptr);
  CHECK(waitFor([&] { return bar->isVisible(); }, Timeout));
  CHECK(findItem(bar, QStringLiteral("letter_Я")) != nullptr);
  show.screenshot(QStringLiteral("library-1280-large"));
  // The smallest window: fewer letters, none shorter than 16 px, all inside.
  show.resize(640, 420);
  CHECK(waitFor([&] {
    const qsizetype shown = bar->property("shown").toList().size();
    const int step = bar->property("step").toInt();
    return shown >= 2 && step >= 16 &&
           static_cast<double>(shown * step + 28) <= bar->height() + 0.5;
  }, Timeout));
  CHECK(findItem(bar, QStringLiteral("letter_Я")) != nullptr);
  show.screenshot(QStringLiteral("library-640-large"));
  library->setProperty("density", QStringLiteral("medium"));

  // The Filters button shows the filters; those in use show as chips that
  // drop them.
  show.resize(1600, 900);
  library->setProperty("favoritesOnly", true);
  show.page()->setProperty("filtersOpen", true);
  QQuickItem* chip = nullptr;
  CHECK(waitFor([&] {
    chip = findItem(show.page(), QStringLiteral("filterChip_favorites"));
    return chip != nullptr && chip->isVisible();
  }, Timeout));
  CHECK(waitFor([&] { return show.find("libraryFilters")->property("visible").toBool(); }, Timeout));
  show.screenshot(QStringLiteral("library-1600-filters"));
  {
    // In the open filters a gamepad's d-pad goes from list to list (the
    // popup is outside the shell, but served the same), and a list's Up
    // and Down do not change it.
    ui::InputRouter router;
    router.setWindow(show.window);
    auto* played = qobject_cast<QQuickItem*>(show.find("libraryPlayed"));
    REQUIRE(played != nullptr);
    played->forceActiveFocus(Qt::TabFocusReason);
    REQUIRE(waitFor([&] { return played->hasActiveFocus(); }, Timeout));
    const int before = played->property("currentIndex").toInt();
    router.route(platform::InputAction::Down, false);
    CHECK(waitFor([&] { return !played->hasActiveFocus() && show.window->activeFocusItem() != nullptr; }, Timeout));
    CHECK(played->property("currentIndex").toInt() == before);
    router.route(platform::InputAction::Up, false);
    CHECK(waitFor([&] { return played->hasActiveFocus(); }, Timeout));
  }
  REQUIRE(chip != nullptr);
  QMetaObject::invokeMethod(chip, "clicked");
  CHECK_FALSE(library->property("favoritesOnly").toBool());
  show.page()->setProperty("filtersOpen", false);

  // Sort and order say what they are set to; the card size has its own
  // button, outside the filters.
  {
    QQuickItem* sort = findItem(show.page(), QStringLiteral("librarySortButton"));
    QQuickItem* order = findItem(show.page(), QStringLiteral("libraryOrder"));
    REQUIRE(sort != nullptr);
    REQUIRE(order != nullptr);
    library->setProperty("sortBy", QStringLiteral("DateCreated"));
    library->setProperty("descending", true);
    CHECK(sort->property("text").toString() == QCoreApplication::translate("LibraryPage", "Date added"));
    CHECK(order->property("text").toString() == QCoreApplication::translate("LibraryPage", "Descending"));
    CHECK_FALSE(sort->property("iconOnly").toBool());
    CHECK(findItem(show.page(), QStringLiteral("libraryDensity")) != nullptr);
    show.screenshot(QStringLiteral("library-1600-sorted"));
    show.resize(860, 700);
    CHECK(waitFor([&] { return sort->property("iconOnly").toBool(); }, Timeout));
    show.resize(1600, 900);
  }

  // Nothing left by the filters: they can all go at once.
  {
    QQuickItem* empty = findItem(show.page(), QStringLiteral("libraryEmpty"));
    REQUIRE(empty != nullptr);
    library->setProperty("genres", QStringList{QStringLiteral("No such genre")});
    library->setProperty("playedFilter", 1);
    CHECK(empty->property("title").toString() == QCoreApplication::translate("LibraryPage", "Nothing matches these filters"));
    CHECK(empty->property("retryVisible").toBool());
    QMetaObject::invokeMethod(empty, "retry");
    CHECK(library->property("genres").toStringList().isEmpty());
    CHECK(library->property("playedFilter").toInt() == 0);
    // Without filters an empty library says so, with nothing to clear.
    CHECK(empty->property("title").toString() == QCoreApplication::translate("LibraryPage", "This library is empty"));
    CHECK_FALSE(empty->property("retryVisible").toBool());
  }
}

TEST_CASE("Search: under All a row per kind, each with its own card shape") {
  Showcase show;
  show.resize(1600, 900);
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));
  show.navigator->navigate(QStringLiteral("search"));
  REQUIRE(waitFor([&] { return show.item("searchField") != nullptr; }, Timeout));
  show.item("searchField")->setProperty("text", QStringLiteral("се"));
  QQuickItem* groups = nullptr;
  REQUIRE(waitFor([&] { return (groups = show.item("searchGroups")) != nullptr && groups->isVisible(); }, Timeout));
  CHECK_FALSE(show.item("searchResults")->isVisible());
  for (const char* kind : {"movies", "series", "episodes", "people"}) {
    CAPTURE(std::string(kind));
    QQuickItem* row = findItem(groups, QStringLiteral("searchGroup_") + QLatin1String(kind));
    REQUIRE(row != nullptr);
    CHECK(waitFor([&] { return row->isVisible() && row->property("count").toInt() > 0; }, Timeout));
  }
  CHECK_FALSE(findItem(groups, QStringLiteral("searchGroup_music"))->isVisible());
  // "се" starts one film's name: it is the top result, first.
  QQuickItem* best = findItem(groups, QStringLiteral("searchGroup_bestMatch"));
  REQUIRE(best != nullptr);
  CHECK(waitFor([&] { return best->isVisible() && best->property("count").toInt() == 1; }, Timeout));
  // Episodes as 16:9 stills, people round.
  const auto shapeIn = [&](const char* kind) {
    QQuickItem* row = findItem(groups, QStringLiteral("searchGroup_") + QLatin1String(kind));
    QQuickItem* card = nullptr;
    QMetaObject::invokeMethod(row->property("view").value<QQuickItem*>(), "itemAtIndex",
                              Q_RETURN_ARG(QQuickItem*, card), Q_ARG(int, 0));
    return card ? card->property("shape").toString() : QString();
  };
  CHECK(waitFor([&] { return shapeIn("episodes") == QLatin1String("thumb"); }, Timeout));
  CHECK(shapeIn("people") == QLatin1String("circle"));
  CHECK(shapeIn("movies") == QLatin1String("poster"));
  Showcase::settle(500);
  show.screenshot(QStringLiteral("search-1600-all"));
  // Down from the field goes to the first row, the top result.
  show.item("searchField")->forceActiveFocus(Qt::TabFocusReason);
  QTest::keyClick(show.window, Qt::Key_Down);
  CHECK(waitFor([&] { return best->hasActiveFocus(); }, Timeout));

  // One kind: one grid.
  QMetaObject::invokeMethod(show.item("searchKind_movies"), "clicked");
  CHECK(waitFor([&] { return show.item("searchResults")->isVisible() && !groups->isVisible(); }, Timeout));

  // Nothing found: the shared empty state.
  show.item("searchField")->setProperty("text", QStringLiteral("zzzz"));
  QQuickItem* nothing = nullptr;
  CHECK(waitFor([&] { return (nothing = show.item("searchNothing")) != nullptr && nothing->isVisible(); }, Timeout));
  show.screenshot(QStringLiteral("search-1600-nothing"));
}

namespace {
  // As the Wayland plugin does when the window goes to a screen with
  // another scale: the screen's factor, then the window told at once.
  void setScreenScale(QQuickWindow* window, qreal factor) {
    QHighDpiScaling::setScreenFactor(window->screen(), factor);
    QWindowSystemInterface::handleWindowDevicePixelRatioChanged<QWindowSystemInterface::SynchronousDelivery>(window);
  }
}

TEST_CASE("A person's films and series as tabs; a collection with Play") {
  Showcase show;
  show.resize(1600, 900);
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));
  REQUIRE(show.navigator->navigate(QStringLiteral("person/p0")));
  QQuickItem* kinds = nullptr;
  REQUIRE(waitFor([&] { return (kinds = show.item("personKinds")) != nullptr && kinds->isVisible(); }, Timeout));
  QQuickItem* grid = show.item("personGrid");
  REQUIRE(grid != nullptr);
  CHECK(waitFor([&] { return grid->property("count").toInt() == 2; }, Timeout));
  CHECK(show.item("personFavorite")->isVisible());
  Showcase::settle(400);
  show.screenshot(QStringLiteral("person-1600"));
  QMetaObject::invokeMethod(findItem(kinds, QStringLiteral("personKinds_1")), "clicked");
  CHECK(waitFor([&] { return grid->property("count").toInt() == 1; }, Timeout));

  REQUIRE(show.navigator->navigate(QStringLiteral("collection/c1")));
  QQuickItem* play = nullptr;
  REQUIRE(waitFor([&] { return (play = show.item("collectionPlay")) != nullptr && play->isVisible(); }, Timeout));
  CHECK(show.item("collectionFavorite")->isVisible());
  Showcase::settle(400);
  show.screenshot(QStringLiteral("collection-1600"));
}

TEST_CASE("A new screen scale on a page with cast photos does not crash") {
  Showcase show;
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));
  show.navigator->navigate(QStringLiteral("item/m1"));
  QQuickItem* photo = nullptr;
  REQUIRE(waitFor([&] {
    photo = show.item("personPhoto");
    return photo != nullptr && photo->property("status").toInt() == 1; // Image.Ready
  }, Timeout));
  const qreal before = show.window->devicePixelRatio();
  // Each photo loads again at the new size; its round mask stays put.
  setScreenScale(show.window, 1.5);
  CHECK(show.window->devicePixelRatio() > before);
  CHECK(waitFor([&] {
    QQuickItem* again = show.item("personPhoto");
    return again != nullptr && again->property("status").toInt() == 1;
  }, Timeout));
  setScreenScale(show.window, 1.0);
  CHECK(waitFor([&] {
    QQuickItem* again = show.item("personPhoto");
    return again != nullptr && again->property("status").toInt() == 1;
  }, Timeout));
}

TEST_CASE("A season of 600 episodes makes the cards and stills of one range only") {
  Showcase show;
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));
  longSeasonStills = 0;
  show.resize(1600, 900);

  show.navigator->navigate(QStringLiteral("item/w1"));
  QObject* episodes = nullptr;
  REQUIRE(waitFor([&] {
    episodes = show.find("episodes");
    return episodes != nullptr && episodes->property("total").toInt() == LongSeason;
  }, Timeout));
  // It opens at the range of the first episode not watched (31: 25-48),
  // with 24 cards, and says how many of the 600 are watched.
  CHECK(waitFor([&] { return episodes->property("range").toInt() == 1; }, Timeout));
  CHECK(episodes->property("count").toInt() == 24);
  CHECK(episodes->property("watched").toInt() == LongSeasonWatched);
  CHECK(episodes->property("rangeCount").toInt() == 25);
  // A last few episodes join the range before: 25 is one range (1-25),
  // 73 is 1-24, 25-48, 49-73; 38 keeps 25-38.
  auto rangeCount = [&](int total) {
    QVariant out;
    QMetaObject::invokeMethod(show.page(), "rangeCountFor", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, total));
    return out.toInt();
  };
  CHECK(rangeCount(24) == 1);
  CHECK(rangeCount(25) == 1);
  CHECK(rangeCount(30) == 1);
  CHECK(rangeCount(31) == 2);
  CHECK(rangeCount(38) == 2);
  CHECK(rangeCount(73) == 3);
  CHECK(rangeCount(600) == 25);
  QVariant end;
  QMetaObject::invokeMethod(show.page(), "rangeEnd", Q_RETURN_ARG(QVariant, end), Q_ARG(QVariant, 2), Q_ARG(QVariant, 73));
  CHECK(end.toInt() == 73);
  QQuickItem* card = nullptr;
  QMetaObject::invokeMethod(episodes, "itemAt", Q_RETURN_ARG(QQuickItem*, card), Q_ARG(int, 0));
  REQUIRE(card != nullptr);
  CHECK(card->property("number").toString() == QStringLiteral("25"));
  QQuickItem* ranges = show.item("episodeRanges");
  REQUIRE(ranges != nullptr);
  CHECK(ranges->isVisible());

  QObject* flick = show.find("itemFlick");
  REQUIRE(flick != nullptr);
  flick->setProperty("contentY", 560);
  show.screenshot(QStringLiteral("series-1600-long-season"));
  // Only that range's stills were asked for, not the season's 600.
  CHECK(waitFor([&] { return longSeasonStills.load() > 0; }, Timeout));
  Showcase::settle(500);
  MESSAGE("stills asked for: ", longSeasonStills.load());
  CHECK(longSeasonStills.load() <= 2 * 24);

  // Another range replaces the cards (still 24) and their numbers; the
  // last one has the remaining 24 (577-600).
  episodes->setProperty("range", 24);
  CHECK(waitFor([&] { return episodes->property("count").toInt() == 24; }, Timeout));
  QMetaObject::invokeMethod(episodes, "itemAt", Q_RETURN_ARG(QQuickItem*, card), Q_ARG(int, 23));
  REQUIRE(card != nullptr);
  CHECK(card->property("number").toString() == QStringLiteral("600"));
  // The 25 ranges do not fit: the row scrolls, with arrows, and the range
  // chosen comes into view.
  CHECK(show.item("episodeRangesNext")->isVisible());
  QQuickItem* rangeTabs = show.item("episodeRangeTabs");
  REQUIRE(rangeTabs != nullptr);
  CHECK(waitFor([&] { return rangeTabs->property("contentX").toReal() > 0; }, Timeout));
  QQuickItem* lastTab = findItem(rangeTabs, QStringLiteral("episodeRange_24"));
  REQUIRE(lastTab != nullptr);
  CHECK(waitFor([&] {
    const qreal left = lastTab->x() - rangeTabs->property("contentX").toReal();
    return left >= -1 && left + lastTab->width() <= rangeTabs->width() + 1;
  }, Timeout));
  // Clicking it plays that episode, not the 24th of the season.
  QString played;
  show.screens->ui()->setPlayHandler([&](const QString& id, qint64, const QString&) { played = id; });
  QMetaObject::invokeMethod(card, "clicked");
  CHECK(waitFor([&] { return !played.isEmpty(); }, Timeout));
  CHECK(played == episodeId(QStringLiteral("w1"), 1, LongSeason));
  show.screens->ui()->setPlayHandler([](const QString&, qint64, const QString&) {});
  Showcase::settle(500);
  CHECK(longSeasonStills.load() <= 4 * 24);
}

TEST_CASE("Settings: the search leaves the matching rows and marks the words") {
  Showcase show;
  show.navigator->navigate(QStringLiteral("settings"));
  REQUIRE(waitFor([&] { return show.find("settingsSearch") != nullptr; }, Timeout));
  QObject* list = show.find("settingsList");
  REQUIRE(list != nullptr);
  // One section at a time: the first one, Interface.
  const int first = list->property("count").toInt();
  CHECK(first > 3);
  CHECK(first < 20);
  show.resize(1600, 900);
  // The section list: one entry per section, signing out last; choosing
  // one shows it alone.
  REQUIRE(waitFor([&] { return show.item("settingsSection_diagnostics") != nullptr; }, Timeout));
  QObject* searchModel = list->property("model").value<QObject*>();
  REQUIRE(searchModel != nullptr);
  const QVariantList sections = searchModel->property("allSections").toList();
  REQUIRE(sections.size() > 5);
  CHECK(sections.first().toMap().value(QStringLiteral("id")) == QStringLiteral("interface"));
  CHECK(sections.last().toMap().value(QStringLiteral("id")) == QStringLiteral("account"));
  CHECK(show.item("settingsSection_updates") != nullptr);
  show.screenshot(QStringLiteral("settings-1600"));
  // Every section the application registers has an icon file (light and
  // dark), and Interface and Appearance are told apart.
  QQuickItem* settingsPage = show.page();
  REQUIRE(settingsPage != nullptr);
  const auto iconFor = [&](const char* id) {
    QVariant icon;
    QMetaObject::invokeMethod(settingsPage, "iconFor", Q_RETURN_ARG(QVariant, icon),
                              Q_ARG(QVariant, QString::fromLatin1(id)));
    return icon.toUrl();
  };
  for (const char* id : {"playback", "subtitles", "audio", "interface", "appearance", "window", "library", "music",
                         "input", "syncplay", "downloads", "integrations", "remote", "account",
                         "diagnostics", "legacy", "updates", "links"}) {
    CAPTURE(id);
    const QUrl icon = iconFor(id);
    REQUIRE(icon.scheme() == QStringLiteral("qrc"));
    const QString file = QLatin1Char(':') + icon.path();
    CHECK(QFile::exists(file));
    CHECK(QFile::exists(QString(file).replace(QStringLiteral("/icons/"), QStringLiteral("/icons-dark/"))));
  }
  // Every section has its own icon.
  {
    QSet<QUrl> icons;
    int sectionCount = 0;
    for (const char* id : {"playback", "subtitles", "audio", "interface", "appearance", "window", "library", "music",
                           "input", "syncplay", "downloads", "integrations", "remote", "account",
                           "diagnostics", "legacy", "updates", "links"}) {
      icons.insert(iconFor(id));
      ++sectionCount;
    }
    CHECK(icons.size() == sectionCount);
  }
  // The wheel scrolls the settings anywhere on the page: in the margin on
  // the left and under the section list too, not only over the cards.
  REQUIRE(show.item("settingsSection_appearance") != nullptr);
  QMetaObject::invokeMethod(show.item("settingsSection_appearance"), "clicked");
  REQUIRE(waitFor([&] { return show.item("settingsSection_appearance")->property("current").toBool(); }, Timeout));
  show.resize(1600, 400);
  Showcase::settle(300);
  {
    const auto wheelAt = [&](QPointF at) {
      const QPointF scene = settingsPage->mapToScene(at);
      QWheelEvent event(scene, show.window->mapToGlobal(scene), QPoint(), QPoint(0, -120), Qt::NoButton,
                        Qt::NoModifier, Qt::NoScrollPhase, false);
      QCoreApplication::sendEvent(show.window, &event);
      Showcase::settle(500);
      return list->property("contentY").toDouble();
    };
    const double top = list->property("contentY").toDouble();
    const double margin = wheelAt(QPointF(4, settingsPage->height() / 2));
    CHECK(margin > top + 50);
    const double underSections = wheelAt(QPointF(60, settingsPage->height() - 20));
    // Further down, or already at the end of the page.
    const double end = list->property("contentHeight").toDouble() - list->property("height").toDouble()
                       + list->property("originY").toDouble();
    CAPTURE(end);
    CHECK((underSections > margin + 50 || underSections >= end - 1));
    list->setProperty("contentY", top);
    Showcase::settle(200);
  }
  show.resize(1600, 900);
  // The accent as round swatches; the custom colour's field only with Custom.
  Showcase::settle(200);
  CHECK(show.item("swatch_teal") != nullptr);
  CHECK(show.item("setting_appearance/accentCustom") == nullptr);
  show.screenshot(QStringLiteral("settings-1600-appearance"));
  QMetaObject::invokeMethod(show.item("settingsSection_diagnostics"), "clicked");
  CHECK(waitFor([&] { return show.item("settingsSection_diagnostics")->property("current").toBool(); }, Timeout));
  CHECK(waitFor([&] { return list->property("count").toInt() < first; }, Timeout));
  CHECK(show.item("setting_diagnostics/saveReport") != nullptr);
  CHECK(waitFor([&] { return show.item("setting_interface/language") == nullptr; }, Timeout));
  show.screenshot(QStringLiteral("settings-1600-diagnostics"));
  // An update ready to install: the toast over the settings.
  QMetaObject::invokeMethod(show.window->findChild<QQuickItem*>(QStringLiteral("shell")), "showLink", Q_ARG(QVariant, QStringLiteral("Version 0.0.2 is ready to install.")),
                            Q_ARG(QVariant, QStringLiteral("Restart and update")),
                            Q_ARG(QVariant, QUrl(QStringLiteral("jfd-test-update:restart"))));
  waitFor([] { return false; }, 400);
  show.screenshot(QStringLiteral("settings-1600-update-toast"));
  QMetaObject::invokeMethod(show.window->findChild<QQuickItem*>(QStringLiteral("toast")), "hide");
  // The search looks in every section, not only the one shown.
  show.find("settingsSearch")->setProperty("text", QStringLiteral("discord"));
  CHECK(waitFor([&] { return show.item("setting_integrations/discord") != nullptr; }, Timeout));
  show.find("settingsSearch")->setProperty("text", QStringLiteral("цвет"));
  CHECK(waitFor([&] { return list->property("count").toInt() > 0 && show.item("setting_integrations/discord") == nullptr; }, Timeout));
  show.resize(1600, 900);
  show.screenshot(QStringLiteral("settings-1600-search"));
  show.find("settingsSearch")->setProperty("text", QStringLiteral("zzzz"));
  CHECK(waitFor([&] { return list->property("count").toInt() == 0; }, Timeout));
  CHECK(show.find("settingsNothingFound")->property("visible").toBool());
  // Cleared, the section chosen comes back.
  show.find("settingsSearch")->setProperty("text", QString());
  CHECK(waitFor([&] { return show.item("setting_diagnostics/saveReport") != nullptr; }, Timeout));
}

TEST_CASE("Discord: what to show, by kind and by library") {
  Showcase show;
  show.resize(1600, 900);
  show.navigator->navigate(QStringLiteral("settings"));
  REQUIRE(waitFor([&] { return show.item("settingsSection_integrations") != nullptr; }, Timeout));
  QMetaObject::invokeMethod(show.item("settingsSection_integrations"), "clicked");
  waitFor([] { return false; }, 400);
  // Off, Discord's options are shown but disabled; the buttons say a verb.
  REQUIRE(show.settings().setValue(integrations::keys::Discord, false));
  REQUIRE(waitFor([&] { return show.item("setting_integrations/discordPoster") != nullptr; }, Timeout));
  CHECK(waitFor([&] { return !show.item("setting_integrations/discordPoster")->property("available").toBool(); }, Timeout));
  CHECK(show.item("setting_integrations/discord")->property("available").toBool());
  show.screenshot(QStringLiteral("settings-1600-discord-off"));
  REQUIRE(show.settings().setValue(integrations::keys::Discord, true));
  CHECK(waitFor([&] { return show.item("setting_integrations/discordPoster")->property("available").toBool(); }, Timeout));
  QQuickItem* choose = show.item("setting_integrations/discordChoose");
  REQUIRE(choose != nullptr);
  CHECK(choose->property("actionText").toString() != choose->property("label").toString());
  show.screenshot(QStringLiteral("settings-1600-discord"));

  // A collection only points at items in other libraries: no switch.
  withCollectionsView = true;
  show.screens->home().reload();
  REQUIRE(waitFor([&] { return show.screens->home().libraries()->count() == 3; }, Timeout));
  withCollectionsView = false;
  // What is stored is read back.
  REQUIRE(show.settings().setValue(integrations::keys::DiscordHiddenLibraries, QStringLiteral("tv")));

  REQUIRE(show.navigator->navigate(QStringLiteral("discordPrivacy")));
  REQUIRE(waitFor([&] { return show.item("discordLibrary_movies_switch") != nullptr; }, Timeout));
  CHECK(show.item("discordKind_discordMusic_switch")->property("checked").toBool());
  CHECK(show.item("discordKind_discordAudiobooks_switch")->property("checked").toBool());
  CHECK(show.item("discordKind_discordVideos_switch")->property("checked").toBool());
  CHECK(show.item("discordLibrary_movies_switch")->property("checked").toBool());
  CHECK_FALSE(show.item("discordLibrary_tv_switch")->property("checked").toBool());
  QQuickItem* collections = show.item("discordLibrary_collections");
  REQUIRE(collections != nullptr);
  CHECK_FALSE(collections->isVisible());
  CHECK(show.item("discordLibrary_movies")->isVisible());
  show.screenshot(QStringLiteral("discord-privacy-1600"));
  REQUIRE(show.settings().setValue(integrations::keys::DiscordHiddenLibraries, QString()));

  // Switching a library off stores its id; switching a kind off stores false.
  QMetaObject::invokeMethod(show.item("discordLibrary_movies_switch"), "toggle");
  QMetaObject::invokeMethod(show.item("discordLibrary_movies_switch"), "toggled");
  CHECK(waitFor([&] {
    return show.settings().value(integrations::keys::DiscordHiddenLibraries).toString() == QStringLiteral("movies");
  }, Timeout));
  CHECK_FALSE(show.item("discordLibrary_movies_switch")->property("checked").toBool());
  QMetaObject::invokeMethod(show.item("discordKind_discordMusic_switch"), "toggle");
  QMetaObject::invokeMethod(show.item("discordKind_discordMusic_switch"), "toggled");
  CHECK(waitFor([&] { return show.settings().value(integrations::keys::DiscordMusic) == QVariant(false); }, Timeout));
  show.screenshot(QStringLiteral("discord-privacy-1600-off"));
}

namespace {
  QQuickItem* findComboBox(QQuickItem* item) {
    if (item == nullptr || !item->isVisible()) return nullptr;
    if (item->inherits("QQuickComboBox")) return item;
    for (QQuickItem* child : item->childItems())
      if (QQuickItem* found = findComboBox(child)) return found;
    return nullptr;
  }
} // namespace

TEST_CASE("Menus by gamepad: the account menu and a drop-down list, lit entries with lines between") {
  Showcase show;
  show.resize(1280, 800);
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));
  ui::InputRouter router;
  router.setWindow(show.window);

  // The account button, reached by the d-pad; A opens its menu with the
  // first entry lit and focused.
  auto* account = show.window->findChild<QQuickItem*>(QStringLiteral("railAccount"));
  REQUIRE(account != nullptr);
  account->forceActiveFocus(Qt::TabFocusReason);
  auto* menu = show.window->findChild<QObject*>(QStringLiteral("accountMenu"));
  REQUIRE(menu != nullptr);
  router.route(platform::InputAction::Select, false);
  REQUIRE(waitFor([&] { return menu->property("opened").toBool(); }, Timeout));
  REQUIRE(waitFor([&] {
    QQuickItem* focused = show.window->activeFocusItem();
    return focused != nullptr && focused->objectName() == QStringLiteral("popupEntry");
  }, Timeout));
  const QStringList entries = menu->property("entries").toStringList();
  REQUIRE(entries.size() >= 3);
  router.route(platform::InputAction::Down, false);
  CHECK(show.window->activeFocusItem()->property("text").toString() == entries.at(1));
  show.screenshot(QStringLiteral("account-menu-gamepad"));
  // Up from the first entry goes round to the last.
  router.route(platform::InputAction::Up, false);
  router.route(platform::InputAction::Up, false);
  CHECK(show.window->activeFocusItem()->property("text").toString() == entries.last());
  // B closes it; the focus is back on the account button.
  router.route(platform::InputAction::Back, false);
  REQUIRE(waitFor([&] { return !menu->property("visible").toBool(); }, Timeout));
  CHECK(waitFor([&] { return show.window->activeFocusItem() == account; }, Timeout));
  // A again and Down to the second entry, A: it goes there.
  router.route(platform::InputAction::Select, false);
  REQUIRE(waitFor([&] { return menu->property("opened").toBool(); }, Timeout));
  router.route(platform::InputAction::Down, false);
  router.route(platform::InputAction::Select, false);
  CHECK(waitFor([&] { return !menu->property("visible").toBool(); }, Timeout));
  CHECK(waitFor([&] { return show.navigator->currentName() != QStringLiteral("home"); }, Timeout));

  // A drop-down list with a long entry: the list is as wide as its longest
  // entry, so nothing is cut. (Discord's lists work only with Discord on.)
  REQUIRE(show.settings().setValue(integrations::keys::Discord, true));
  show.navigator->navigate(QStringLiteral("settings"));
  REQUIRE(waitFor([&] { return show.item("settingsSection_integrations") != nullptr; }, Timeout));
  QMetaObject::invokeMethod(show.item("settingsSection_integrations"), "clicked");
  Showcase::settle(400);
  QQuickItem* combo = findComboBox(show.page());
  REQUIRE(combo != nullptr);
  auto* popup = combo->property("popup").value<QObject*>();
  REQUIRE(popup != nullptr);
  // The settings list keeps the focus on its current row: make the row
  // with the list current first.
  QQuickItem* settingsList = show.item("settingsList");
  REQUIRE(settingsList != nullptr);
  for (QQuickItem* n = combo; n && n->parentItem(); n = n->parentItem()) {
    if (n->parentItem()->parentItem() == settingsList) {
      settingsList->setProperty("currentIndex", n->property("index"));
      break;
    }
  }
  settingsList->forceActiveFocus(Qt::TabFocusReason);
  combo->forceActiveFocus(Qt::TabFocusReason);
  REQUIRE(waitFor([&] { return combo->hasActiveFocus(); }, Timeout));
  router.route(platform::InputAction::Select, false);
  REQUIRE(waitFor([&] { return popup->property("opened").toBool(); }, Timeout));
  CHECK(popup->property("width").toDouble() >= combo->width());
  // The list is not shorter than its entries: it never scrolls under the pointer.
  auto* list = popup->property("contentItem").value<QQuickItem*>();
  REQUIRE(list != nullptr);
  CHECK(list->height() + 0.5 >= list->property("contentHeight").toDouble());
  router.route(platform::InputAction::Down, false);
  show.screenshot(QStringLiteral("settings-choice-open"));
  router.route(platform::InputAction::Back, false);
  CHECK(waitFor([&] { return !popup->property("visible").toBool(); }, Timeout));
}

TEST_CASE("Dialogs: sized to their text and buttons; a destructive one starts on Cancel, in red") {
  Showcase show;
  show.resize(1600, 900);
  REQUIRE(waitFor([&] { return show.screens->home().featured()->count() == 5; }, Timeout));
  ui::InputRouter router;
  router.setWindow(show.window);
  auto* shell = show.window->findChild<QQuickItem*>(QStringLiteral("shell"));
  REQUIRE(shell != nullptr);
  QSignalSpy signOut(shell, SIGNAL(signOutRequested()));

  // A setting that applies after a restart has a chip by its name; the
  // others have none.
  show.navigator->navigate(QStringLiteral("settings"));
  REQUIRE(waitFor([&] { return show.item("setting_interface/language") != nullptr; }, Timeout));
  QQuickItem* languageChip = Showcase::findItem(show.item("setting_interface/language"), QStringLiteral("restartChip"));
  REQUIRE(languageChip != nullptr);
  CHECK(languageChip->isVisible());
  QQuickItem* tvModeChip = Showcase::findItem(show.item("setting_interface/tvMode"), QStringLiteral("restartChip"));
  REQUIRE(tvModeChip != nullptr);
  CHECK_FALSE(tvModeChip->isVisible());
  show.screenshot(QStringLiteral("settings-1600-interface"));

  auto* confirm = show.window->findChild<QObject*>(QStringLiteral("signOutConfirm"));
  REQUIRE(confirm != nullptr);
  QMetaObject::invokeMethod(confirm, "open");
  REQUIRE(waitFor([&] { return confirm->property("opened").toBool(); }, Timeout));
  // The panel holds the title, the text and the buttons, in that order
  // (a templated Dialog is 0 high without its own implicit height).
  auto* header = confirm->property("header").value<QQuickItem*>();
  auto* content = confirm->property("contentItem").value<QQuickItem*>();
  auto* footer = confirm->property("footer").value<QQuickItem*>();
  REQUIRE(header != nullptr);
  REQUIRE(content != nullptr);
  REQUIRE(footer != nullptr);
  const double height = confirm->property("height").toDouble();
  CHECK(content->height() > 0);
  CHECK(height >= header->height() + content->height() + footer->height());
  const auto top = [](QQuickItem* item) { return item->mapToScene(QPointF(0, 0)).y(); };
  CHECK(top(content) >= top(header) + header->height() - 0.5);
  CHECK(top(footer) >= top(content) + content->height() - 0.5);
  QQuickItem* panel = Showcase::findItem(confirm->property("background").value<QQuickItem*>(), QStringLiteral("dialogPanel"));
  REQUIRE(panel != nullptr);
  CHECK(panel->height() == doctest::Approx(height));
  // Destructive: the focus starts on Cancel and the main button is red.
  REQUIRE(waitFor([&] {
    QQuickItem* focused = show.window->activeFocusItem();
    return focused != nullptr && focused->objectName() == QStringLiteral("dialogReject");
  }, Timeout));
  // With its ring, so the gamepad shows where A goes.
  CHECK(show.window->activeFocusItem()->property("visualFocus").toBool());
  QQuickItem* accept = Showcase::findItem(footer, QStringLiteral("dialogAccept"));
  REQUIRE(accept != nullptr);
  const QColor fill = accept->property("primaryFill").value<QColor>();
  CHECK(fill.red() > 2 * fill.green());
  show.screenshot(QStringLiteral("dialog-sign-out"));
  // A on Cancel keeps the session.
  router.route(platform::InputAction::Select, false);
  REQUIRE(waitFor([&] { return !confirm->property("visible").toBool(); }, Timeout));
  CHECK(signOut.isEmpty());
  // Right reaches Sign out; A signs out.
  QMetaObject::invokeMethod(confirm, "open");
  REQUIRE(waitFor([&] { return confirm->property("opened").toBool(); }, Timeout));
  REQUIRE(waitFor([&] { return show.window->activeFocusItem() != nullptr
                               && show.window->activeFocusItem()->objectName() == QStringLiteral("dialogReject"); }, Timeout));
  router.route(platform::InputAction::Right, false);
  CHECK(show.window->activeFocusItem() == accept);
  show.screenshot(QStringLiteral("dialog-sign-out-accept-focus"));
  router.route(platform::InputAction::Select, false);
  CHECK(waitFor([&] { return signOut.count() == 1; }, Timeout));
  REQUIRE(waitFor([&] { return !confirm->property("visible").toBool(); }, Timeout));

  // In the light palette too.
  QObject* theme = show.engine.singletonInstance<QObject*>("Jfd.Ui.Theme", "Theme");
  theme->setProperty("colors", ui::lightPalette());
  QMetaObject::invokeMethod(confirm, "open");
  REQUIRE(waitFor([&] { return confirm->property("opened").toBool(); }, Timeout));
  show.screenshot(QStringLiteral("dialog-sign-out-light"));
  QMetaObject::invokeMethod(confirm, "close");
  REQUIRE(waitFor([&] { return !confirm->property("visible").toBool(); }, Timeout));
  theme->setProperty("colors", ui::depthPalette());

  // A dialog that is not destructive starts on its main button.
  auto* check = show.window->findChild<QObject*>(QStringLiteral("gamepadCheck"));
  REQUIRE(check != nullptr);
  QMetaObject::invokeMethod(check, "open");
  REQUIRE(waitFor([&] { return check->property("opened").toBool(); }, Timeout));
  REQUIRE(waitFor([&] { return show.window->activeFocusItem() != nullptr
                               && show.window->activeFocusItem()->objectName() == QStringLiteral("dialogAccept"); }, Timeout));
  CHECK_FALSE(show.window->activeFocusItem()->property("destructive").toBool());
  CHECK(check->property("height").toDouble() > 150);
  show.screenshot(QStringLiteral("dialog-gamepad-check"));
  QMetaObject::invokeMethod(check, "close");
  REQUIRE(waitFor([&] { return !check->property("visible").toBool(); }, Timeout));

  // The on-screen keyboard (a gamepad in use, Select on a field): an
  // opaque panel, the letter keys set off from it.
  QQuickItem* search = show.item("settingsSearch");
  REQUIRE(search != nullptr);
  QQuickItem* input = nullptr;
  const std::function<void(QQuickItem*)> findInput = [&](QQuickItem* item) {
    if (input == nullptr && item->inherits("QQuickTextInput")) input = item;
    for (QQuickItem* child : item->childItems()) findInput(child);
  };
  findInput(search);
  REQUIRE(input != nullptr);
  input->forceActiveFocus(Qt::TabFocusReason);
  router.route(platform::InputAction::Select, false);
  auto* keyboard = show.window->findChild<QQuickItem*>(QStringLiteral("onScreenKeyboard"));
  REQUIRE(keyboard != nullptr);
  REQUIRE(waitFor([&] { return keyboard->isVisible(); }, Timeout));
  const auto keyboardColours = [&] {
    const QColor board = keyboard->property("color").value<QColor>();
    CHECK(board.alphaF() == doctest::Approx(1.0));
    // A letter key that is not highlighted, against the panel.
    QQuickItem* key = Showcase::findItem(keyboard, QStringLiteral("key_s"));
    REQUIRE(key != nullptr);
    const QColor keyFill = key->property("color").value<QColor>();
    CHECK(keyFill != board);
    CHECK(std::abs(keyFill.lightnessF() - board.lightnessF()) > 0.03);
  };
  keyboardColours();
  show.screenshot(QStringLiteral("onscreen-keyboard"));
  theme->setProperty("colors", ui::lightPalette());
  keyboardColours();
  show.screenshot(QStringLiteral("onscreen-keyboard-light"));
  theme->setProperty("colors", ui::depthPalette());
  router.route(platform::InputAction::Back, false);
  CHECK(waitFor([&] { return !keyboard->isVisible(); }, Timeout));
}
