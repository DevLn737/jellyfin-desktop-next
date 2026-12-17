#pragma once

#include <jfd/api/Result.h>
#include <jfd/library/ItemListModel.h>

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

#include <optional>

namespace jfd::api {
  class JellyfinClient;
}

namespace jfd::library {

  class LibraryUpdates;

  // Search as you type: the query goes out once typing pauses, and only the
  // answer to the latest text is shown, however the answers arrive.
  //
  // Titles (films, series, episodes, videos), music (albums, artists,
  // playlists, tracks) and people (actors, directors) are searched; people
  // come from a request of their own and are listed after the rest. A
  // failed people request leaves them out without an error.
  class SearchModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(jfd::library::ItemListModel* results READ results CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
    // Which results show: "all", "movies", "series", "episodes", "people"
    // or "music". The answer is not asked again for a change.
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY kindChanged)
    // How many results of each kind the latest answer has, "all" included.
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY countsChanged)
    // The latest answer by kind, for "all" shown as rows: episodes with
    // 16:9 stills, the rest with their posters.
    Q_PROPERTY(jfd::library::ItemListModel* movies READ movies CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* series READ series CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* episodes READ episodes CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* people READ people CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* music READ music CONSTANT)
    // The one result that matches the text best (its name the text, then
    // starting with it), as a wide card; empty when nothing stands out.
    Q_PROPERTY(jfd::library::ItemListModel* bestMatch READ bestMatch CONSTANT)

  public:
    struct Options {
      int delayMs = 300;
      int limit = 60;
      int peopleLimit = 12;
      int cardWidth = 200;
      qreal devicePixelRatio = 1.0;
    };

    SearchModel(api::JellyfinClient& client, Options options, QObject* parent = nullptr);
    explicit SearchModel(api::JellyfinClient& client, QObject* parent = nullptr)
        : SearchModel(client, Options{}, parent) {}

    QString text() const { return m_text; }
    void setText(const QString& text);
    ItemListModel* results() { return &m_results; }
    bool loading() const { return m_loading; }
    QString errorText() const { return m_errorText; }
    QString kind() const { return m_kind; }
    void setKind(const QString& kind);
    QVariantMap counts() const { return m_counts; }
    ItemListModel* movies() { return &m_movies; }
    ItemListModel* series() { return &m_series; }
    ItemListModel* episodes() { return &m_episodes; }
    ItemListModel* people() { return &m_peopleResults; }
    ItemListModel* music() { return &m_music; }
    ItemListModel* bestMatch() { return &m_best; }
    // The kind a result of `type` belongs to ("movies", ..., or "").
    static QString kindOf(const QString& type);

    void follow(LibraryUpdates& updates);

    // Sends the current text now instead of after the delay (Enter).
    Q_INVOKABLE void submit();

  Q_SIGNALS:
    void textChanged();
    void loadingChanged();
    void errorTextChanged();
    void kindChanged();
    void countsChanged();

  private:
    void setLoading(bool loading);
    void setError(const QString& text);
    // Shows the results once both requests answered.
    void finish();
    // Fills the results with the latest answer's entries of the kind shown.
    void showKind();
    void setAll(QList<ItemListModel::Entry> entries);

    api::JellyfinClient& m_client;
    Options m_options;
    QString m_text;
    QString m_sent;
    ItemListModel m_results;
    QTimer m_delay;
    quint64 m_serial = 0;
    // The answers to the latest request so far.
    std::optional<api::Result<api::ItemPage>> m_items;
    std::optional<QList<api::Item>> m_people;
    bool m_loading = false;
    QString m_errorText;
    QString m_kind = QStringLiteral("all");
    QList<ItemListModel::Entry> m_all;
    QVariantMap m_counts;
    ItemListModel m_movies;
    ItemListModel m_series;
    ItemListModel m_episodes;
    ItemListModel m_peopleResults;
    ItemListModel m_music;
    ItemListModel m_best;
  };

} // namespace jfd::library
