#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QSortFilterProxyModel>
#include <QList>
#include <QUrl>
#include <QVariantList>
#include <qqmlintegration.h>

namespace jfd::settings {
  class Settings;
  struct SectionDescriptor;
  struct SettingDescriptor;
} // namespace jfd::settings

namespace jfd::ui {

  // Every visible setting of every visible section, in screen order, for
  // the settings screen. Labels come translated. Values follow the store.
  class SettingsModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use AppSettings.model")
  public:
    enum Role {
      KeyRole = Qt::UserRole + 1,
      SectionIdRole,
      SectionTitleRole,
      TypeRole,
      LabelRole,
      DescriptionRole,
      ValueRole,
      ChoicesRole,
      MinimumRole,
      MaximumRole,
      StepRole,
      UnitRole,
      RequiresRestartRole,
      IsDefaultRole,
      // Actions: the question asked before triggering; empty for none.
      ConfirmationRole,
      // Actions: the short verb on the button; empty: the label.
      ActionTextRole,
      // False while the setting it depends on is off (Discord's options
      // while Discord is off): shown, but disabled.
      AvailableRole,
      ShownRole,
    };

    explicit SettingsModel(settings::Settings& settings, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The row of a full key, or -1.
    Q_INVOKABLE int indexOf(const QString& key) const;
    // Whether every word of `text` is in the row's label, description,
    // section title or choices, translated or in English, whatever the case.
    bool matches(int row, const QString& text) const;

    // Type names used in the "type" role.
    static QString typeName(int type);

  private:
    struct Row {
      const settings::SectionDescriptor* section;
      const settings::SettingDescriptor* setting;
      QString key;
    };

    void onValueChanged(const QString& key);

    settings::Settings& m_settings;
    QList<Row> m_rows;
  };

  // The settings a search leaves, in screen order (the settings screen's
  // search field). An empty `text` leaves those of `section`, or all.
  class SettingsSearch : public QSortFilterProxyModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(jfd::ui::SettingsModel* settings READ settings WRITE setSettings NOTIFY settingsChanged)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // The sections left, in screen order: { id, title, row } with the row
    // of their first setting (the screen's section list).
    Q_PROPERTY(QVariantList sections READ sections NOTIFY countChanged)
    // Every section, in screen order: { id, title } (the list beside the
    // settings, which stays whole while one section is shown).
    Q_PROPERTY(QVariantList allSections READ allSections NOTIFY settingsChanged)
    // The one section shown while `text` is empty; empty shows them all.
    // A search looks in every section.
    Q_PROPERTY(QString section READ section WRITE setSection NOTIFY sectionChanged)
  public:
    explicit SettingsSearch(QObject* parent = nullptr);

    SettingsModel* settings() const { return m_settings; }
    void setSettings(SettingsModel* settings);
    QString text() const { return m_text; }
    void setText(const QString& text);
    int count() const { return rowCount(); }
    QVariantList sections() const;
    QVariantList allSections() const;
    QString section() const { return m_section; }
    void setSection(const QString& section);

  Q_SIGNALS:
    void settingsChanged();
    void textChanged();
    void sectionChanged();
    void countChanged();

  protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

  private:
    QPointer<SettingsModel> m_settings;
    QString m_text;
    QString m_section;
  };

  // The QML face of the settings store: AppSettings.value("interface/scale"),
  // AppSettings.setValue(...), AppSettings.trigger(...). Bindings that read
  // values should also read `revision`, which changes with every value, so
  // they re-evaluate:
  //   enabled: AppSettings.revision, AppSettings.value("discord/enabled")
  class AppSettings : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(jfd::ui::SettingsModel* model READ model NOTIFY attached)
    Q_PROPERTY(bool ready READ ready NOTIFY attached)

  public:
    explicit AppSettings(QObject* parent = nullptr);

    // Called once by the application before loading the window.
    void attach(settings::Settings* settings);
    settings::Settings* settings() const { return m_settings; }

    int revision() const { return m_revision; }
    SettingsModel* model() const { return m_model; }
    bool ready() const { return m_settings != nullptr; }

    Q_INVOKABLE QVariant value(const QString& key) const;
    Q_INVOKABLE bool setValue(const QString& key, const QVariant& value);
    Q_INVOKABLE void reset(const QString& key);
    Q_INVOKABLE void trigger(const QString& key);
    // For a "folder" setting: the folder picker's answer as a native path,
    // and a path as the URL the picker starts in.
    Q_INVOKABLE QString localPath(const QUrl& url) const;
    Q_INVOKABLE QUrl folderUrl(const QString& path) const;

  Q_SIGNALS:
    void revisionChanged();
    void valueChanged(const QString& key, const QVariant& value);
    void attached();

  private:
    settings::Settings* m_settings = nullptr;
    SettingsModel* m_model = nullptr;
    int m_revision = 0;
  };

} // namespace jfd::ui
