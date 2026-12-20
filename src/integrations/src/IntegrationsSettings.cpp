#include <jfd/integrations/IntegrationsSettings.h>

#include <QCoreApplication>

#include <tuple>
#include <utility>

namespace jfd::integrations {

  namespace {
    QString key(QLatin1String fullKey) {
      return QString(fullKey).section(QLatin1Char('/'), 1);
    }
  } // namespace

  bool registerIntegrationsSettings(settings::SettingsRegistry& registry) {
    settings::SectionDescriptor section;
    section.id = QStringLiteral("integrations");
    section.context = "IntegrationsSettings";
    section.title = QT_TRANSLATE_NOOP("IntegrationsSettings", "Discord");
    section.order = 900;

    settings::SettingDescriptor discord;
    discord.key = key(keys::Discord);
    discord.type = settings::SettingType::Bool;
    discord.defaultValue = false;
    discord.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Show what I watch in Discord");
    section.settings.append(discord);

    settings::SettingDescriptor hidden;
    hidden.key = key(keys::DiscordHidden);
    hidden.type = settings::SettingType::Bool;
    hidden.defaultValue = false;
    hidden.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Hide from Discord for now");
    hidden.enabledWhen = keys::Discord;
    section.settings.append(hidden);

    settings::SettingDescriptor detail;
    detail.key = key(keys::DiscordDetail);
    detail.type = settings::SettingType::Choice;
    detail.defaultValue = QStringLiteral("full");
    detail.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "What Discord shows");
    detail.choices = {
        {QStringLiteral("full"), QT_TRANSLATE_NOOP("IntegrationsSettings", "Title, episode and time")},
        {QStringLiteral("kind"), QT_TRANSLATE_NOOP("IntegrationsSettings", "Only \"Watching a movie\", no title")},
    };
    detail.enabledWhen = keys::Discord;
    section.settings.append(detail);

    const std::pair<QLatin1String, const char*> kinds[] = {
        {keys::DiscordMovies, QT_TRANSLATE_NOOP("IntegrationsSettings", "Show movies in Discord")},
        {keys::DiscordSeries, QT_TRANSLATE_NOOP("IntegrationsSettings", "Show series in Discord")},
        {keys::DiscordMusic, QT_TRANSLATE_NOOP("IntegrationsSettings", "Show music in Discord")},
        {keys::DiscordLiveTv, QT_TRANSLATE_NOOP("IntegrationsSettings", "Show TV channels in Discord")},
        {keys::DiscordAudiobooks, QT_TRANSLATE_NOOP("IntegrationsSettings", "Show audiobooks in Discord")},
        {keys::DiscordVideos, QT_TRANSLATE_NOOP("IntegrationsSettings", "Show other videos in Discord")},
    };
    for (const auto& [kind, label] : kinds) {
      settings::SettingDescriptor shown;
      shown.key = key(kind);
      shown.label = label;
      shown.type = settings::SettingType::Bool;
      shown.defaultValue = true;
      shown.hidden = true;
      section.settings.append(shown);
    }
    settings::SettingDescriptor libraries;
    libraries.key = key(keys::DiscordHiddenLibraries);
    libraries.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Libraries hidden from Discord");
    libraries.type = settings::SettingType::String;
    libraries.defaultValue = QString();
    libraries.hidden = true;
    section.settings.append(libraries);

    settings::SettingDescriptor choose;
    choose.key = key(keys::DiscordChoose);
    choose.type = settings::SettingType::Action;
    choose.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Kinds and libraries shown");
    choose.actionText = QT_TRANSLATE_NOOP("IntegrationsSettings", "Choose");
    choose.enabledWhen = keys::Discord;
    section.settings.append(choose);

    for (const auto& [linkKey, label, fallback] :
         {std::tuple{keys::DiscordLink1, QT_TRANSLATE_NOOP("IntegrationsSettings", "First link button"), "auto"},
          std::tuple{keys::DiscordLink2, QT_TRANSLATE_NOOP("IntegrationsSettings", "Second link button"), "auto"}}) {
      settings::SettingDescriptor link;
      link.key = key(linkKey);
      link.type = settings::SettingType::Choice;
      link.defaultValue = QString::fromLatin1(fallback);
      link.label = label;
      link.description = QT_TRANSLATE_NOOP("IntegrationsSettings", "A button friends see on your status");
      link.choices = {
          {QStringLiteral("auto"), QT_TRANSLATE_NOOP("IntegrationsSettings", "Automatic")},
          {QStringLiteral("none"), QT_TRANSLATE_NOOP("IntegrationsSettings", "None")},
          {QStringLiteral("imdb"), nullptr, QStringLiteral("IMDb")},
          {QStringLiteral("tmdb"), nullptr, QStringLiteral("TMDB")},
          {QStringLiteral("shikimori"), nullptr, QStringLiteral("Shikimori")},
          {QStringLiteral("anilist"), nullptr, QStringLiteral("AniList")},
          {QStringLiteral("myanimelist"), nullptr, QStringLiteral("MyAnimeList")},
          {QStringLiteral("letterboxd"), nullptr, QStringLiteral("Letterboxd")},
          {QStringLiteral("trakt"), nullptr, QStringLiteral("Trakt")},
          {QStringLiteral("musicbrainz"), nullptr, QStringLiteral("MusicBrainz")},
          {QStringLiteral("lastfm"), nullptr, QStringLiteral("Last.fm")},
      };
      link.enabledWhen = keys::Discord;
    section.settings.append(link);
    }

    settings::SettingDescriptor join;
    join.key = key(keys::DiscordJoinButton);
    join.type = settings::SettingType::Bool;
    join.defaultValue = false;
    join.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "\"Join\" button in a room");
    join.description = QT_TRANSLATE_NOOP("IntegrationsSettings", "Shares your server and room IDs");
    join.enabledWhen = keys::Discord;
    section.settings.append(join);

    settings::SettingDescriptor poster;
    poster.key = key(keys::DiscordPoster);
    poster.type = settings::SettingType::Bool;
    poster.defaultValue = false;
    poster.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Show the poster in Discord");
    poster.description = QT_TRANSLATE_NOOP("IntegrationsSettings", "May show your server's address");
    poster.enabledWhen = keys::Discord;
    section.settings.append(poster);

    if (!registry.registerSection(section)) return false;

    // Updates have their own section; earlier versions kept them in the
    // one above.
    settings::SectionDescriptor updateSection;
    updateSection.id = QStringLiteral("updates");
    updateSection.context = "IntegrationsSettings";
    updateSection.title = QT_TRANSLATE_NOOP("IntegrationsSettings", "Updates");
    updateSection.order = 950;
    updateSection.adoptions = {
        {QStringLiteral("integrations/checkForUpdates"), key(keys::CheckForUpdates)},
        {QStringLiteral("integrations/updateChannel"), key(keys::UpdateChannel)},
    };

    settings::SettingDescriptor updates;
    updates.key = key(keys::CheckForUpdates);
    updates.type = settings::SettingType::Bool;
    updates.defaultValue = true;
    updates.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Check for updates at startup");
    updateSection.settings.append(updates);

    settings::SettingDescriptor channel;
    channel.key = key(keys::UpdateChannel);
    channel.type = settings::SettingType::Choice;
    // The first builds for the group are pre-releases.
    channel.defaultValue = QStringLiteral("beta");
    channel.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Update channel");
    channel.choices = {
        {QStringLiteral("beta"), QT_TRANSLATE_NOOP("IntegrationsSettings", "Beta")},
        {QStringLiteral("stable"), QT_TRANSLATE_NOOP("IntegrationsSettings", "Stable")},
    };
    updateSection.settings.append(channel);

    settings::SettingDescriptor checkNow;
    checkNow.key = key(keys::CheckNow);
    checkNow.type = settings::SettingType::Action;
    // The version this is, and a check for a newer one beside it.
    checkNow.label = QT_TRANSLATE_NOOP("IntegrationsSettings", "Version %1");
    checkNow.actionText = QT_TRANSLATE_NOOP("IntegrationsSettings", "Check");
    updateSection.settings.append(checkNow);

    return registry.registerSection(updateSection);
  }

} // namespace jfd::integrations
