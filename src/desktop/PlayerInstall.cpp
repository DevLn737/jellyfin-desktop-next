#include "AppServices.h"

#include <jfd/account/Account.h>
#include <jfd/session/GroupModel.h>

#include <jfd/account/SignIn.h>
#include <jfd/api/BitrateTest.h>
#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>
#include <jfd/platform/DisplayModeSwitcher.h>
#include <jfd/platform/DisplayModes.h>
#include <jfd/playback/AttachmentFonts.h>
#include <jfd/playback/PlayerOptions.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/ui/HdrOutput.h>
#include <jfd/ui/LibraryUi.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/PlayerModel.h>
#include <jfd/ui/PlayerSession.h>

#include <ChapterFrames.h>
#include <MpvPlayer.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <deque>
#include <iterator>
#include <memory>

namespace jfd::desktop {

  namespace {
    const QString AutoSkipKey = QStringLiteral("playback/autoSkipSegments");
    const QString HdrKey = QStringLiteral("playback/hdr10");
    const QString VolumeKey = QStringLiteral("playback/defaultVolume");
    const QString AutoNextKey = QStringLiteral("playback/autoNextEpisode");
    const QString ShowClockKey = QStringLiteral("playback/showClock");
    const QString SeekStepKey = QStringLiteral("playback/seekStep");
    const QString ClickToPauseKey = QStringLiteral("playback/clickToPause");
    const QString PipWindowKey = QStringLiteral("playback/pipWindow");
    const QString ChapterFramesKey = QStringLiteral("playback/chapterFramesFromVideo");
    const QString HwdecKey = QStringLiteral("playback/hardwareDecoding");
    const QString RefreshRateSwitchKey = QStringLiteral("playback/refreshRateSwitch");
    const QString RefreshRateSettleKey = QStringLiteral("playback/refreshRateSettleMs");
    const QString DisplayResampleKey = QStringLiteral("playback/displayResample");

    // mpv's video-sync: its default follows the audio clock.
    QByteArray videoSync(bool displayResample) {
      return displayResample ? QByteArrayLiteral("display-resample") : QByteArrayLiteral("audio");
    }
    const QString AudioLanguageKey = QStringLiteral("audio/language");
    const QString SubtitleLanguageKey = QStringLiteral("subtitles/language");
    const QString SubtitleModeKey = QStringLiteral("subtitles/mode");
    const QString AudioSection = QStringLiteral("audio/");
    const QString StableVolumeKey = QStringLiteral("audio/stableVolume");
    const QString ClearDialogueKey = QStringLiteral("audio/clearDialogue");
    const QString SubtitleSection = QStringLiteral("subtitles/");

    // ISO 639-2/B codes, as Jellyfin names stream languages. The labels are
    // listed per section: each section translates in its own context.
    const char* const AudioLanguageLabels[] = {
        QT_TRANSLATE_NOOP("AudioSettings", "As on the server"),
        QT_TRANSLATE_NOOP("AudioSettings", "Russian"),
        QT_TRANSLATE_NOOP("AudioSettings", "English"),
        QT_TRANSLATE_NOOP("AudioSettings", "Japanese"),
        QT_TRANSLATE_NOOP("AudioSettings", "Ukrainian"),
        QT_TRANSLATE_NOOP("AudioSettings", "German"),
        QT_TRANSLATE_NOOP("AudioSettings", "French"),
        QT_TRANSLATE_NOOP("AudioSettings", "Spanish"),
        QT_TRANSLATE_NOOP("AudioSettings", "Italian"),
        QT_TRANSLATE_NOOP("AudioSettings", "Korean"),
        QT_TRANSLATE_NOOP("AudioSettings", "Chinese"),
    };
    const char* const SubtitleLanguageLabels[] = {
        QT_TRANSLATE_NOOP("SubtitleSettings", "As on the server"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Russian"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "English"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Japanese"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Ukrainian"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "German"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "French"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Spanish"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Italian"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Korean"),
        QT_TRANSLATE_NOOP("SubtitleSettings", "Chinese"),
    };

    QList<settings::Choice> languageChoices(const char* const (&labels)[11]) {
      const char* codes[] = {"", "rus", "eng", "jpn", "ukr", "ger", "fre", "spa", "ita", "kor", "chi"};
      QList<settings::Choice> choices;
      for (std::size_t i = 0; i < std::size(codes); ++i) choices.append({QLatin1String(codes[i]), labels[i]});
      return choices;
    }

    const QString MaxBitrateKey = QStringLiteral("playback/maxBitrate");

    // The transcoding settings: key inside the section, the 2.x key, the
    // DeviceProfileOptions field, labels.
    struct TranscodeSetting {
      const char* key;
      const char* legacyKey;
      bool api::DeviceProfileOptions::*field;
      const char* label;
      const char* description;
    };
    const TranscodeSetting TranscodeSettings[] = {
        {"alwaysTranscode", "video.always_force_transcode", &api::DeviceProfileOptions::alwaysForceTranscode,
         QT_TRANSLATE_NOOP("PlayerSettings", "Always transcode video"),
         QT_TRANSLATE_NOOP("PlayerSettings", "Even videos the player can play")},
        {"forceTranscodeHevc", "video.force_transcode_hevc", &api::DeviceProfileOptions::forceTranscodeHevc,
         QT_TRANSLATE_NOOP("PlayerSettings", "Transcode HEVC"), nullptr},
        {"forceTranscodeAv1", "video.force_transcode_av1", &api::DeviceProfileOptions::forceTranscodeAv1,
         QT_TRANSLATE_NOOP("PlayerSettings", "Transcode AV1"), nullptr},
        {"forceTranscode4k", "video.force_transcode_4k", &api::DeviceProfileOptions::forceTranscode4k,
         QT_TRANSLATE_NOOP("PlayerSettings", "Transcode 4K"), nullptr},
        {"forceTranscodeHdr", "video.force_transcode_hdr", &api::DeviceProfileOptions::forceTranscodeHdr,
         QT_TRANSLATE_NOOP("PlayerSettings", "Transcode HDR"), nullptr},
        {"forceTranscodeHi10p", "video.force_transcode_hi10p", &api::DeviceProfileOptions::forceTranscodeHi10p,
         QT_TRANSLATE_NOOP("PlayerSettings", "Transcode 10-bit H.264"), nullptr},
        {"forceTranscodeDolbyVision", "video.force_transcode_dovi",
         &api::DeviceProfileOptions::forceTranscodeDolbyVision,
         QT_TRANSLATE_NOOP("PlayerSettings", "Transcode Dolby Vision"), nullptr},
        {"allowTranscodeToHevc", "video.allow_transcode_to_hevc", &api::DeviceProfileOptions::allowTranscodeToHevc,
         QT_TRANSLATE_NOOP("PlayerSettings", "Allow transcoding to HEVC"),
         QT_TRANSLATE_NOOP("PlayerSettings", "If the server can encode HEVC")},
        {"preferTranscodeToHevc", "video.prefer_transcode_to_h265", &api::DeviceProfileOptions::preferTranscodeToHevc,
         QT_TRANSLATE_NOOP("PlayerSettings", "Prefer HEVC when transcoding"), nullptr},
    };

    api::DeviceProfileOptions profileOptions(const settings::Settings& settings) {
      api::DeviceProfileOptions options;
      for (const TranscodeSetting& setting : TranscodeSettings)
        options.*setting.field = settings.value(QStringLiteral("playback/") + QLatin1String(setting.key)).toBool();
      return options;
    }

    bool isTranscodeKey(const QString& key) {
      for (const TranscodeSetting& setting : TranscodeSettings)
        if (key == QStringLiteral("playback/") + QLatin1String(setting.key)) return true;
      return false;
    }

    playback::TrackDefaults trackDefaults(const settings::Settings& settings) {
      playback::TrackDefaults defaults;
      defaults.audioLanguage = settings.value(AudioLanguageKey).toString();
      defaults.subtitleLanguage = settings.value(SubtitleLanguageKey).toString();
      const QString mode = settings.value(SubtitleModeKey).toString();
      defaults.subtitleMode = mode == QLatin1String("always")   ? playback::SubtitleMode::Always
                              : mode == QLatin1String("forced") ? playback::SubtitleMode::OnlyForced
                              : mode == QLatin1String("off")    ? playback::SubtitleMode::Off
                                                                : playback::SubtitleMode::Default;
      return defaults;
    }

    // The passthrough settings: key inside the audio section, mpv's codec.
    const std::pair<const char*, const char*> PassthroughSettings[] = {
        {"passthroughAc3", "ac3"},  {"passthroughEac3", "eac3"},     {"passthroughDts", "dts"},
        {"passthroughDtsHd", "dts-hd"}, {"passthroughTruehd", "truehd"}};

    playback::AudioOptions audioOptions(const settings::Settings& settings) {
      playback::AudioOptions options;
      options.device = settings.value(QStringLiteral("audio/device")).toString();
      options.channels = settings.value(QStringLiteral("audio/channels")).toString();
      for (const auto& [key, codec] : PassthroughSettings)
        if (settings.value(AudioSection + QLatin1String(key)).toBool()) options.passthrough.append(QLatin1String(codec));
      options.normalizeDownmix = settings.value(QStringLiteral("audio/normalizeDownmix")).toBool();
      options.exclusive = settings.value(QStringLiteral("audio/exclusive")).toBool();
      return options;
    }

    playback::SubtitleStyle subtitleStyle(const settings::Settings& settings) {
      const auto value = [&](const char* key) { return settings.value(SubtitleSection + QLatin1String(key)); };
      playback::SubtitleStyle style;
      style.font = value("font").toString();
      style.color = value("color").toString();
      style.borderColor = value("borderColor").toString();
      style.borderSize = value("borderSize").toString().toInt();
      style.backgroundColor = value("backgroundColor").toString();
      style.backgroundAlpha = value("backgroundAlpha").toString();
      style.placement = value("placement").toString();
      style.size = value("size").toString().toInt();
      style.assOverride = value("assOverride").toString();
      style.assScaleBorderAndShadow = value("assScaleBorderAndShadow").toBool();
      return style;
    }

    void applyAudio(media::MpvPlayer& player, const settings::Settings& settings) {
      QStringList devices;
      for (const QVariant& device : player.property("audio-device-list").toList())
        devices.append(device.toMap().value(QStringLiteral("name")).toString());
      player.setProperties(playback::audioProperties(audioOptions(settings), devices));
    }

    void applySubtitles(media::MpvPlayer& player, const settings::Settings& settings) {
      player.setProperties(playback::subtitleProperties(subtitleStyle(settings)));
    }

    // Labels for the audio devices found at start. The registry keeps label
    // pointers, so they live as long as the program; a label without a
    // translation is shown as is.
    std::deque<QByteArray>& deviceLabels() {
      static std::deque<QByteArray> labels;
      return labels;
    }

    // One of the four subtitle sizes (-1 is mpv's own, 38): the nearest.
    int snapSubtitleSize(int size) {
      if (size <= 0) return -1;
      constexpr int sizes[] = {24, 38, 48, 60};
      int best = 38;
      for (int candidate : sizes)
        if (std::abs(candidate - size) < std::abs(best - size)) best = candidate;
      return best == 38 ? -1 : best;
    }

    settings::SettingDescriptor choiceSetting(const char* key, const QString& defaultValue, const char* label,
                                              QList<settings::Choice> choices, const char* legacyKey = nullptr) {
      settings::SettingDescriptor setting;
      setting.key = QLatin1String(key);
      setting.type = settings::SettingType::Choice;
      setting.defaultValue = defaultValue;
      setting.label = label;
      setting.choices = std::move(choices);
      if (legacyKey != nullptr) setting.legacyKey = QLatin1String(legacyKey);
      return setting;
    }

    settings::SettingDescriptor boolSetting(const char* key, bool defaultValue, const char* label,
                                            const char* legacyKey = nullptr) {
      settings::SettingDescriptor setting;
      setting.key = QLatin1String(key);
      setting.type = settings::SettingType::Bool;
      setting.defaultValue = defaultValue;
      setting.label = label;
      if (legacyKey != nullptr) setting.legacyKey = QLatin1String(legacyKey);
      return setting;
    }

    // The 2.x client's color choices.
    QList<settings::Choice> colorChoices(const char* defaultLabel) {
      return {{QString(), defaultLabel},
              {QStringLiteral("#FFFFFF"), QT_TRANSLATE_NOOP("SubtitleSettings", "White")},
              {QStringLiteral("#EEEEEE"), QT_TRANSLATE_NOOP("SubtitleSettings", "Light grey")},
              {QStringLiteral("#CCCCCC"), QT_TRANSLATE_NOOP("SubtitleSettings", "Grey")},
              {QStringLiteral("#FBF93E"), QT_TRANSLATE_NOOP("SubtitleSettings", "Yellow")},
              {QStringLiteral("#FFFFCC"), QT_TRANSLATE_NOOP("SubtitleSettings", "Light yellow")},
              {QStringLiteral("#EEEDB8"), QT_TRANSLATE_NOOP("SubtitleSettings", "Pale yellow")},
              {QStringLiteral("#000000"), QT_TRANSLATE_NOOP("SubtitleSettings", "Black")}};
    }

    bool registerAudioSettings(settings::SettingsRegistry& registry) {
      settings::SectionDescriptor section;
      section.id = QStringLiteral("audio");
      section.context = "AudioSettings";
      section.title = QT_TRANSLATE_NOOP("AudioSettings", "Sound");
      section.order = 102;

      settings::SettingDescriptor language = choiceSetting(
          "language", QString(), QT_TRANSLATE_NOOP("AudioSettings", "Audio language"), languageChoices(AudioLanguageLabels));
      section.settings.append(language);

      // mpv lists the outputs once, at start; a device plugged in later
      // shows after a restart.
      QList<settings::Choice> devices{{QStringLiteral("auto"), QT_TRANSLATE_NOOP("AudioSettings", "System default")}};
      for (const media::MpvPlayer::AudioDevice& device : media::MpvPlayer::listAudioDevices()) {
        if (device.name == QLatin1String("auto")) continue;
        deviceLabels().push_back(device.description.isEmpty() ? device.name.toUtf8() : device.description.toUtf8());
        devices.append({device.name, deviceLabels().back().constData()});
      }
      settings::SettingDescriptor device = choiceSetting("device", QStringLiteral("auto"),
                                                         QT_TRANSLATE_NOOP("AudioSettings", "Output device"),
                                                         std::move(devices), "audio.device");
      section.settings.append(device);

      // mpv's audio-channels; the 2.x client's values.
      settings::SettingDescriptor channels = choiceSetting(
          "channels", QStringLiteral("auto-safe"), QT_TRANSLATE_NOOP("AudioSettings", "Speakers"),
          {{QStringLiteral("auto-safe"), QT_TRANSLATE_NOOP("AudioSettings", "As the device reports")},
           {QStringLiteral("2.0"), QT_TRANSLATE_NOOP("AudioSettings", "Stereo")},
           {QStringLiteral("5.1,2.0"), QT_TRANSLATE_NOOP("AudioSettings", "5.1")},
           {QStringLiteral("7.1,5.1,2.0"), QT_TRANSLATE_NOOP("AudioSettings", "7.1")}},
          "audio.channels");
      section.settings.append(channels);

      settings::SettingDescriptor normalize = boolSetting(
          "normalizeDownmix", false, QT_TRANSLATE_NOOP("AudioSettings", "Even out mixed-down sound"), "audio.normalize");
      normalize.description = QT_TRANSLATE_NOOP("AudioSettings", "Quieter, but nothing clips");
      section.settings.append(normalize);

      settings::SettingDescriptor stable =
          boolSetting("stableVolume", false, QT_TRANSLATE_NOOP("AudioSettings", "Stable volume"));
      stable.description = QT_TRANSLATE_NOOP("AudioSettings", "Quiet scenes louder, loud ones quieter");
      section.settings.append(stable);

      settings::SettingDescriptor dialogue =
          boolSetting("clearDialogue", false, QT_TRANSLATE_NOOP("AudioSettings", "Clear dialogue"));
      dialogue.description = QT_TRANSLATE_NOOP("AudioSettings", "Voices louder than music and effects");
      section.settings.append(dialogue);

      const char* passthroughLabels[] = {
          QT_TRANSLATE_NOOP("AudioSettings", "Pass through Dolby Digital (AC3)"),
          QT_TRANSLATE_NOOP("AudioSettings", "Pass through Dolby Digital Plus (E-AC3)"),
          QT_TRANSLATE_NOOP("AudioSettings", "Pass through DTS"),
          QT_TRANSLATE_NOOP("AudioSettings", "Pass through DTS-HD"),
          QT_TRANSLATE_NOOP("AudioSettings", "Pass through Dolby TrueHD")};
      const char* passthroughLegacy[] = {"audio.passthrough.ac3", "audio.passthrough.eac3", "audio.passthrough.dts",
                                         "audio.passthrough.dts-hd", "audio.passthrough.truehd"};
      for (std::size_t i = 0; i < std::size(PassthroughSettings); ++i) {
        settings::SettingDescriptor passthrough =
            boolSetting(PassthroughSettings[i].first, false, passthroughLabels[i], passthroughLegacy[i]);
        if (i == 0)
          passthrough.description = QT_TRANSLATE_NOOP("AudioSettings", "Only with a receiver or TV that decodes it");
        section.settings.append(passthrough);
      }

      // WASAPI exclusive mode; other systems have none.
      settings::SettingDescriptor exclusive = boolSetting(
          "exclusive", false, QT_TRANSLATE_NOOP("AudioSettings", "Exclusive mode"), "audio.exclusive");
      exclusive.description = QT_TRANSLATE_NOOP("AudioSettings", "Other apps go silent while a video plays");
#ifndef Q_OS_WIN
      exclusive.hidden = true;
#endif
      section.settings.append(exclusive);
      return registry.registerSection(std::move(section));
    }

    bool registerSubtitleSettings(settings::SettingsRegistry& registry) {
      settings::SectionDescriptor section;
      section.id = QStringLiteral("subtitles");
      section.context = "SubtitleSettings";
      section.title = QT_TRANSLATE_NOOP("SubtitleSettings", "Subtitles");
      section.order = 104;

      section.settings.append(choiceSetting(
          "mode", QStringLiteral("default"), QT_TRANSLATE_NOOP("SubtitleSettings", "Show subtitles"),
          {{QStringLiteral("default"), QT_TRANSLATE_NOOP("SubtitleSettings", "As on the server")},
           {QStringLiteral("always"), QT_TRANSLATE_NOOP("SubtitleSettings", "Always, in the subtitle language")},
           {QStringLiteral("forced"), QT_TRANSLATE_NOOP("SubtitleSettings", "Only forced (signs and songs)")},
           {QStringLiteral("off"), QT_TRANSLATE_NOOP("SubtitleSettings", "Off")}}));
      section.settings.append(choiceSetting("language", QString(),
                                            QT_TRANSLATE_NOOP("SubtitleSettings", "Subtitle language"),
                                            languageChoices(SubtitleLanguageLabels)));

      // mpv sub-font-size; "Normal" is mpv's own (38). Older values (the
      // 2.x client's and ours) snap to the nearest of the four.
      settings::SettingDescriptor size = choiceSetting(
          "size", QStringLiteral("-1"), QT_TRANSLATE_NOOP("SubtitleSettings", "Size"),
          {{QStringLiteral("24"), QT_TRANSLATE_NOOP("SubtitleSettings", "Small")},
           {QStringLiteral("-1"), QT_TRANSLATE_NOOP("SubtitleSettings", "Normal")},
           {QStringLiteral("48"), QT_TRANSLATE_NOOP("SubtitleSettings", "Large")},
           {QStringLiteral("60"), QT_TRANSLATE_NOOP("SubtitleSettings", "Huge")}},
          "subtitles.size");
      size.fromLegacy = [](const QVariant& value) {
        return QVariant(QString::number(snapSubtitleSize(value.toString().toInt())));
      };
      size.description = QT_TRANSLATE_NOOP("SubtitleSettings", "Plain subtitles, such as SRT");
      section.settings.append(size);

      // Generic names fontconfig and Windows resolve to an installed font.
      section.settings.append(choiceSetting(
          "font", QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Font"),
          {{QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Default (sans serif)")},
           {QStringLiteral("serif"), QT_TRANSLATE_NOOP("SubtitleSettings", "Serif")},
           {QStringLiteral("monospace"), QT_TRANSLATE_NOOP("SubtitleSettings", "Monospace")}},
          "subtitles.font"));
      section.settings.append(choiceSetting("color", QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Text colour"),
                                            colorChoices(QT_TRANSLATE_NOOP("SubtitleSettings", "Default (white)")),
                                            "subtitles.color"));
      section.settings.append(choiceSetting(
          "borderSize", QStringLiteral("-1"), QT_TRANSLATE_NOOP("SubtitleSettings", "Outline"),
          {{QStringLiteral("-1"), QT_TRANSLATE_NOOP("SubtitleSettings", "Default")},
           {QStringLiteral("0"), QT_TRANSLATE_NOOP("SubtitleSettings", "None")},
           {QStringLiteral("1"), QT_TRANSLATE_NOOP("SubtitleSettings", "Thin")},
           {QStringLiteral("2"), QT_TRANSLATE_NOOP("SubtitleSettings", "Narrow")},
           {QStringLiteral("4"), QT_TRANSLATE_NOOP("SubtitleSettings", "Wide")},
           {QStringLiteral("5"), QT_TRANSLATE_NOOP("SubtitleSettings", "Very wide")}},
          "subtitles.border_size"));
      section.settings.append(choiceSetting("borderColor", QString(),
                                            QT_TRANSLATE_NOOP("SubtitleSettings", "Outline colour"),
                                            colorChoices(QT_TRANSLATE_NOOP("SubtitleSettings", "Default (black)")),
                                            "subtitles.border_color"));
      section.settings.append(choiceSetting("backgroundColor", QString(),
                                            QT_TRANSLATE_NOOP("SubtitleSettings", "Background"),
                                            colorChoices(QT_TRANSLATE_NOOP("SubtitleSettings", "None")),
                                            "subtitles.background_color"));
      // Alpha as mpv takes it: FF is opaque.
      section.settings.append(choiceSetting(
          "backgroundAlpha", QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Background transparency"),
          {{QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Opaque")},
           {QStringLiteral("C0"), "25 %"},
           {QStringLiteral("80"), "50 %"},
           {QStringLiteral("40"), "75 %"}},
          "subtitles.background_transparency"));
      section.settings.append(choiceSetting(
          "placement", QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Position"),
          {{QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Bottom centre")},
           {QStringLiteral("left,bottom"), QT_TRANSLATE_NOOP("SubtitleSettings", "Bottom left")},
           {QStringLiteral("right,bottom"), QT_TRANSLATE_NOOP("SubtitleSettings", "Bottom right")},
           {QStringLiteral("center,top"), QT_TRANSLATE_NOOP("SubtitleSettings", "Top centre")},
           {QStringLiteral("left,top"), QT_TRANSLATE_NOOP("SubtitleSettings", "Top left")},
           {QStringLiteral("right,top"), QT_TRANSLATE_NOOP("SubtitleSettings", "Top right")}},
          "subtitles.placement"));

      // mpv's sub-ass-override; empty is mpv's default (scale).
      settings::SettingDescriptor assOverride = choiceSetting(
          "assOverride", QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Styled subtitles"),
          {{QString(), QT_TRANSLATE_NOOP("SubtitleSettings", "Their style, at the chosen size")},
           {QStringLiteral("no"), QT_TRANSLATE_NOOP("SubtitleSettings", "Their style as is")},
           {QStringLiteral("force"), QT_TRANSLATE_NOOP("SubtitleSettings", "The style above")},
           {QStringLiteral("strip"), QT_TRANSLATE_NOOP("SubtitleSettings", "Plain text")}},
          "subtitles.ass_style_override");
      assOverride.description = QT_TRANSLATE_NOOP("SubtitleSettings", "Subtitles with their own style, such as ASS");
      section.settings.append(assOverride);
      settings::SettingDescriptor assScale =
          boolSetting("assScaleBorderAndShadow", true,
                      QT_TRANSLATE_NOOP("SubtitleSettings", "Scale outlines of styled subtitles with the video"),
                      "subtitles.ass_scale_border_and_shadow");
      section.settings.append(assScale);
      return registry.registerSection(std::move(section));
    }
  } // namespace

  bool registerPlayerSettings(settings::SettingsRegistry& registry) {
    settings::SectionDescriptor section;
    section.id = QStringLiteral("playback");
    section.context = "PlayerSettings";
    section.title = QT_TRANSLATE_NOOP("PlayerSettings", "Playback");
    section.order = 100;

    settings::SettingDescriptor autoSkip;
    autoSkip.key = QStringLiteral("autoSkipSegments");
    autoSkip.type = settings::SettingType::Bool;
    autoSkip.defaultValue = false;
    autoSkip.label = QT_TRANSLATE_NOOP("PlayerSettings", "Skip intros and credits automatically");
    autoSkip.description = QT_TRANSLATE_NOOP("PlayerSettings", "When the server knows where they are");
    section.settings.append(autoSkip);

    settings::SettingDescriptor autoNext;
    autoNext.key = QStringLiteral("autoNextEpisode");
    autoNext.type = settings::SettingType::Bool;
    autoNext.defaultValue = true;
    autoNext.label = QT_TRANSLATE_NOOP("PlayerSettings", "Play the next episode automatically");
    section.settings.append(autoNext);

    settings::SettingDescriptor showClock;
    showClock.key = QStringLiteral("showClock");
    showClock.type = settings::SettingType::Bool;
    showClock.defaultValue = true;
    showClock.label = QT_TRANSLATE_NOOP("PlayerSettings", "Show the clock in the player");
    showClock.description = QT_TRANSLATE_NOOP("PlayerSettings", "The time now and when the video ends");
    section.settings.append(showClock);

    settings::SettingDescriptor seekStep;
    seekStep.key = QStringLiteral("seekStep");
    seekStep.type = settings::SettingType::Int;
    seekStep.defaultValue = 15;
    seekStep.minimum = 5;
    seekStep.maximum = 120;
    seekStep.step = 5;
    seekStep.unit = QT_TRANSLATE_NOOP("PlayerSettings", "s");
    seekStep.label = QT_TRANSLATE_NOOP("PlayerSettings", "Seek step");
    seekStep.description = QT_TRANSLATE_NOOP("PlayerSettings", "Arrow keys and skip buttons");
    section.settings.append(seekStep);

    settings::SettingDescriptor clickToPause;
    clickToPause.key = QStringLiteral("clickToPause");
    clickToPause.type = settings::SettingType::Choice;
    clickToPause.defaultValue = QStringLiteral("solo");
    clickToPause.label = QT_TRANSLATE_NOOP("PlayerSettings", "Click on the video to pause");
    clickToPause.description = QT_TRANSLATE_NOOP("PlayerSettings", "Not in rooms");
    clickToPause.choices = {
        {QStringLiteral("solo"), QT_TRANSLATE_NOOP("PlayerSettings", "Except in a room")},
        {QStringLiteral("always"), QT_TRANSLATE_NOOP("PlayerSettings", "Always")},
        {QStringLiteral("never"), QT_TRANSLATE_NOOP("PlayerSettings", "Never")},
    };
    section.settings.append(clickToPause);

    settings::SettingDescriptor pipWindow;
    pipWindow.key = QStringLiteral("pipWindow");
    pipWindow.type = settings::SettingType::Choice;
    pipWindow.defaultValue = QStringLiteral("app");
    pipWindow.label = QT_TRANSLATE_NOOP("PlayerSettings", "Picture in picture window");
    pipWindow.description = QT_TRANSLATE_NOOP("PlayerSettings", "Simple: mpv's own window, no buttons");
    pipWindow.choices = {
        {QStringLiteral("app"), QT_TRANSLATE_NOOP("PlayerSettings", "With buttons")},
        {QStringLiteral("simple"), QT_TRANSLATE_NOOP("PlayerSettings", "Simple")},
    };
    section.settings.append(pipWindow);

    settings::SettingDescriptor chapterFrames;
    chapterFrames.key = QStringLiteral("chapterFramesFromVideo");
    chapterFrames.type = settings::SettingType::Bool;
    chapterFrames.defaultValue = true;
    chapterFrames.label = QT_TRANSLATE_NOOP("PlayerSettings", "Chapter pictures from the video");
    chapterFrames.description = QT_TRANSLATE_NOOP("PlayerSettings", "When the server has none");
    section.settings.append(chapterFrames);

    settings::SettingDescriptor volume;
    volume.key = QStringLiteral("defaultVolume");
    volume.type = settings::SettingType::Int;
    volume.defaultValue = 100;
    volume.minimum = 0;
    volume.maximum = 100;
    volume.step = 5;
    volume.unit = "%";
    volume.label = QT_TRANSLATE_NOOP("PlayerSettings", "Volume at start");
    section.settings.append(volume);

    // Values are mpv's hwdec modes.
    settings::SettingDescriptor hwdec;
    hwdec.key = QStringLiteral("hardwareDecoding");
    hwdec.type = settings::SettingType::Choice;
    hwdec.defaultValue = QStringLiteral("auto-safe");
    hwdec.label = QT_TRANSLATE_NOOP("PlayerSettings", "Hardware decoding");
    hwdec.description = QT_TRANSLATE_NOOP("PlayerSettings", "Turn off if the picture is broken");
    hwdec.choices = {{QStringLiteral("auto-safe"), QT_TRANSLATE_NOOP("PlayerSettings", "On")},
                     {QStringLiteral("auto-copy-safe"), QT_TRANSLATE_NOOP("PlayerSettings", "Copy")},
                     {QStringLiteral("no"), QT_TRANSLATE_NOOP("PlayerSettings", "Off")}};
    hwdec.legacyKey = QStringLiteral("video.hardwareDecoding");
    section.settings.append(hwdec);

    // ADR 0001: off by default, HDR files are tone-mapped to SDR. Shown
    // where the build can drive an HDR10 swap chain (Windows).
    settings::SettingDescriptor hdr;
    hdr.key = QStringLiteral("hdr10");
    hdr.type = settings::SettingType::Bool;
    hdr.defaultValue = false;
    hdr.label = QT_TRANSLATE_NOOP("PlayerSettings", "HDR on HDR displays");
    hdr.description = QT_TRANSLATE_NOOP("PlayerSettings", "When HDR is on in Windows");
    hdr.requiresRestart = true;
    hdr.hidden = !ui::HdrOutput::supported();
    section.settings.append(hdr);

    // Stage 3, package 3.5 (docs/display-refresh-rate.md). Shown where the
    // mode can change: Windows and X11, not Wayland.
    settings::SettingDescriptor refreshRate;
    refreshRate.key = QStringLiteral("refreshRateSwitch");
    refreshRate.type = settings::SettingType::Bool;
    refreshRate.defaultValue = false;
    refreshRate.label = QT_TRANSLATE_NOOP("PlayerSettings", "Match the display to the video's frame rate");
    refreshRate.description = QT_TRANSLATE_NOOP("PlayerSettings", "In full screen. The screen may blink");
    refreshRate.hidden = !platform::displayModesAvailable();
    refreshRate.legacyKey = QStringLiteral("video.refreshrate.auto_switch");
    section.settings.append(refreshRate);

    settings::SettingDescriptor settle;
    settle.key = QStringLiteral("refreshRateSettleMs");
    settle.type = settings::SettingType::Int;
    settle.defaultValue = platform::DisplayModeSwitcher::DefaultSettleMs;
    settle.minimum = 0;
    settle.maximum = platform::DisplayModeSwitcher::MaxSettleMs;
    settle.step = 500;
    settle.unit = QT_TRANSLATE_NOOP("PlayerSettings", "ms");
    settle.label = QT_TRANSLATE_NOOP("PlayerSettings", "Wait for the display after switching");
    settle.description = QT_TRANSLATE_NOOP("PlayerSettings", "Longer helps slow TVs");
    settle.hidden = !platform::displayModesAvailable();
    // Only while the display follows the video.
    settle.enabledWhen = RefreshRateSwitchKey;
    // 2.x kept seconds (3 by default).
    settle.legacyKey = QStringLiteral("video.refreshrate.delay");
    settle.fromLegacy = [](const QVariant& seconds) -> QVariant {
      bool ok = false;
      const double value = seconds.toDouble(&ok);
      if (!ok || value < 0) return {};
      return std::min(platform::DisplayModeSwitcher::MaxSettleMs, static_cast<int>(value * 1000));
    };
    section.settings.append(settle);

    settings::SettingDescriptor resample;
    resample.key = QStringLiteral("displayResample");
    resample.type = settings::SettingType::Bool;
    resample.defaultValue = false;
    resample.label = QT_TRANSLATE_NOOP("PlayerSettings", "Fit the video to the display's refresh rate");
    resample.description = QT_TRANSLATE_NOOP("PlayerSettings", "Smoother motion when the rate cannot change");
    // 2.x's AV sync mode; only its display-resample is kept.
    resample.legacyKey = QStringLiteral("video.sync_mode");
    resample.fromLegacy = [](const QVariant& mode) -> QVariant {
      return mode.toString() == QLatin1String("display-resample");
    };
    section.settings.append(resample);

    // Bits per second; "0" for no limit.
    settings::SettingDescriptor maxBitrate;
    maxBitrate.key = QStringLiteral("maxBitrate");
    maxBitrate.type = settings::SettingType::Choice;
    // "-1": Auto, the measured speed of the link to the server.
    maxBitrate.defaultValue = QStringLiteral("-1");
    maxBitrate.label = QT_TRANSLATE_NOOP("PlayerSettings", "Quality");
    maxBitrate.description = QT_TRANSLATE_NOOP("PlayerSettings", "Higher bitrates are transcoded");
    maxBitrate.choices = {{QStringLiteral("-1"), QT_TRANSLATE_NOOP("PlayerSettings", "Auto")},
                          {QStringLiteral("0"), QT_TRANSLATE_NOOP("PlayerSettings", "Original")},
                          {QStringLiteral("40000000"), QT_TRANSLATE_NOOP("PlayerSettings", "40 Mbit/s")},
                          {QStringLiteral("20000000"), QT_TRANSLATE_NOOP("PlayerSettings", "20 Mbit/s")},
                          {QStringLiteral("10000000"), QT_TRANSLATE_NOOP("PlayerSettings", "10 Mbit/s")},
                          {QStringLiteral("6000000"), QT_TRANSLATE_NOOP("PlayerSettings", "6 Mbit/s")},
                          {QStringLiteral("3000000"), QT_TRANSLATE_NOOP("PlayerSettings", "3 Mbit/s")},
                          {QStringLiteral("1500000"), QT_TRANSLATE_NOOP("PlayerSettings", "1.5 Mbit/s")}};
    section.settings.append(maxBitrate);

    for (const TranscodeSetting& transcode : TranscodeSettings) {
      settings::SettingDescriptor setting;
      setting.key = QLatin1String(transcode.key);
      setting.type = settings::SettingType::Bool;
      setting.defaultValue = false;
      setting.label = transcode.label;
      setting.description = transcode.description;
      setting.legacyKey = QLatin1String(transcode.legacyKey);
      section.settings.append(setting);
    }
    bool ok = registry.registerSection(std::move(section));
    ok = registerAudioSettings(registry) && ok;
    return registerSubtitleSettings(registry) && ok;
  }

  void requestHdrOutput(const settings::Settings& settings) {
    ui::HdrOutput::request(settings.value(HdrKey).toBool());
  }

  namespace {
    Q_LOGGING_CATEGORY(lcQuality, "jfd.app.quality")

    // "Auto" quality: the link to the server is measured at sign-in, and
    // again between files once the last measurement is old, never while a
    // file plays (its own stream would halve the result).
    class AutoQuality final : public QObject {
    public:
      AutoQuality(api::JellyfinClient& client, ui::PlayerModel& model) : QObject(&model), m_client(client), m_model(model) {
        connect(&model, &ui::PlayerModel::stateChanged, this, [this] {
          if (!m_model.active() && stale()) measure();
        });
        connect(&model, &ui::PlayerModel::maxBitrateChanged, this, [this] {
          if (!m_measured.isValid() && !m_model.active()) measure();
        });
      }

      void signedIn() {
        m_measured.invalidate();
        m_model.setAutoBitrate(0);
        measure();
      }

    private:
      static constexpr qint64 RemeasureAfterMs = 30 * 60 * 1000;

      bool stale() const { return !m_measured.isValid() || m_measured.elapsed() > RemeasureAfterMs; }

      void measure() {
        if (m_running || m_model.maxBitrate() != ui::PlayerModel::AutoBitrate) return;
        m_running = true;
        api::measureBitrate(m_client, this, [this](std::optional<std::int64_t> measured) {
          m_running = false;
          if (!measured) {
            qCInfo(lcQuality) << "the connection to the server could not be measured";
            return;
          }
          m_measured.start();
          const std::int64_t limit = api::autoBitrateLimit(*measured);
          qCInfo(lcQuality) << "connection" << *measured / 1000 << "kbit/s; auto limit"
                            << (limit > 0 ? QString::number(limit / 1000) + QStringLiteral(" kbit/s") : QStringLiteral("none"));
          m_model.setAutoBitrate(limit);
        });
      }

      api::JellyfinClient& m_client;
      ui::PlayerModel& m_model;
      QElapsedTimer m_measured;
      bool m_running = false;
    };
  } // namespace

  void installPlayer(AppServices& services, QQmlEngine&) {
    Q_ASSERT(services.session && services.client != nullptr && services.navigator != nullptr);
    services.playerModel =
        std::make_unique<ui::PlayerModel>(*services.session, *services.client, services.player.get(),
                                          nullptr, downloadsReportSink(services));
    ui::PlayerModel& model = *services.playerModel;
    ui::PlayerSession::setInstance(&model);

    // The setting and the player's own switch stay in step.
    settings::Settings& settings = *services.settings;
    model.setAutoSkip(settings.value(AutoSkipKey).toBool());
    {
      const QString sizeKey = SubtitleSection + QLatin1String("size");
      const QString stored = settings.value(sizeKey).toString();
      const QString snapped = QString::number(snapSubtitleSize(stored.toInt()));
      if (stored != snapped) settings.setValue(sizeKey, snapped);
      model.setSubtitleSize(snapped.toInt());
    }
    model.setSubtitlePlacement(settings.value(SubtitleSection + QLatin1String("placement")).toString());
    // On here and on the server: Web's "play the next episode
    // automatically" is the user's choice too.
    auto serverAutoNext = std::make_shared<bool>(true);
    const auto applyAutoNext = [&model, &settings, serverAutoNext] {
      model.setAutoNext(settings.value(AutoNextKey).toBool() && *serverAutoNext);
    };
    applyAutoNext();
    model.setShowClock(settings.value(ShowClockKey).toBool());
    model.setSeekStep(settings.value(SeekStepKey).toInt());
    model.setClickToPause(settings.value(ClickToPauseKey).toString());
    model.setSimplePip(settings.value(PipWindowKey).toString() == QLatin1String("simple"));
    {
      auto* frames = new media::ChapterFrames(
          QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/chapter-frames"), &model);
      frames->prune();
      model.setChapterFrames(frames);
      model.setChapterFramesFromVideo(settings.value(ChapterFramesKey).toBool());
    }
    model.setVolume(settings.value(VolumeKey).toInt());
    model.setStableVolume(settings.value(StableVolumeKey).toBool());
    model.setClearDialogue(settings.value(ClearDialogueKey).toBool());
    media::MpvPlayer* player = services.player.get();
    if (player != nullptr) {
      player->setStringProperty("hwdec", settings.value(HwdecKey).toString().toUtf8());
      player->setStringProperty("video-sync", videoSync(settings.value(DisplayResampleKey).toBool()));
      applyAudio(*player, settings);
      applySubtitles(*player, settings);
    }
    // The display's refresh rate. The switcher (a child of the model) owns
    // the backend; its journal sits next to the settings file. A mode a
    // crashed run left switched comes back now.
    {
      std::unique_ptr<platform::DisplayModes> modes = platform::createSystemDisplayModes();
      auto* switcher = new platform::DisplayModeSwitcher(
          *modes, QFileInfo(settings.filePath()).absoluteDir().filePath(QStringLiteral("display-mode.json")), &model);
      modes.release()->setParent(switcher);
      switcher->restorePending();
      switcher->setSettleMs(settings.value(RefreshRateSettleKey).toInt());
      model.setDisplayModeSwitcher(switcher);
      model.setRefreshRateSwitch(settings.value(RefreshRateSwitchKey).toBool());
      QObject::connect(&settings, &settings::Settings::valueChanged, switcher,
                       [switcher](const QString& key, const QVariant& value) {
                         if (key == RefreshRateSettleKey) switcher->setSettleMs(value.toInt());
                       });
    }
    model.setTrackDefaults(trackDefaults(settings));
    model.setAttachmentFonts(new playback::AttachmentFonts(
        *services.client,
        QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/subtitle-fonts"), &model));
    model.setProfileOptions(profileOptions(settings));
    model.setMaxBitrate(settings.value(MaxBitrateKey).toString().toLongLong());
    QObject::connect(&settings, &settings::Settings::valueChanged, &model,
                     [&model, &settings, player, applyAutoNext](const QString& key, const QVariant& value) {
                       if (key == AutoSkipKey) model.setAutoSkip(value.toBool());
                       else if (isTranscodeKey(key))
                         model.setProfileOptions(profileOptions(settings));
                       else if (key == MaxBitrateKey)
                         model.setMaxBitrate(value.toString().toLongLong());
                       else if (key == AudioLanguageKey || key == SubtitleLanguageKey || key == SubtitleModeKey)
                         model.setTrackDefaults(trackDefaults(settings));
                       else if (key == AutoNextKey) applyAutoNext();
                       else if (key == ShowClockKey) model.setShowClock(value.toBool());
                       else if (key == SeekStepKey) model.setSeekStep(value.toInt());
                       else if (key == ClickToPauseKey) model.setClickToPause(value.toString());
                       else if (key == PipWindowKey) model.setSimplePip(value.toString() == QLatin1String("simple"));
                       else if (key == ChapterFramesKey) model.setChapterFramesFromVideo(value.toBool());
                       else if (key == RefreshRateSwitchKey) model.setRefreshRateSwitch(value.toBool());
                       else if (key == StableVolumeKey) model.setStableVolume(value.toBool());
                       else if (key == ClearDialogueKey) model.setClearDialogue(value.toBool());
                       else if (player == nullptr) return;
                       else if (key == HwdecKey) player->setStringProperty("hwdec", value.toString().toUtf8());
                       else if (key == DisplayResampleKey)
                         player->setStringProperty("video-sync", videoSync(value.toBool()));
                       else if (key.startsWith(AudioSection)) applyAudio(*player, settings);
                       else if (key.startsWith(SubtitleSection)) applySubtitles(*player, settings);
                     });
    QObject::connect(&model, &ui::PlayerModel::autoSkipChanged, &settings,
                     [&model, &settings] { settings.setValue(AutoSkipKey, model.autoSkip()); });
    QObject::connect(&model, &ui::PlayerModel::stableVolumeChanged, &settings,
                     [&model, &settings] { settings.setValue(StableVolumeKey, model.stableVolume()); });
    QObject::connect(&model, &ui::PlayerModel::clearDialogueChanged, &settings,
                     [&model, &settings] { settings.setValue(ClearDialogueKey, model.clearDialogue()); });
    // The subtitles' size and position, changed in the player or in the
    // settings, are the same setting.
    QObject::connect(&settings, &settings::Settings::valueChanged, &model,
                     [&model](const QString& key, const QVariant& value) {
                       if (key == SubtitleSection + QLatin1String("size"))
                         model.setSubtitleSize(value.toString().toInt());
                       else if (key == SubtitleSection + QLatin1String("placement"))
                         model.setSubtitlePlacement(value.toString());
                     });
    QObject::connect(&model, &ui::PlayerModel::subtitleStyleChanged, &settings, [&model, &settings] {
      settings.setValue(SubtitleSection + QLatin1String("size"), QString::number(model.subtitleSize()));
      settings.setValue(SubtitleSection + QLatin1String("placement"), model.subtitlePlacement());
    });

    // A video playing on (the picture-in-picture window outlives the page)
    // would go on as the next user.
    if (services.account)
    {
      auto* autoQuality = new AutoQuality(*services.client, model);
      api::JellyfinClient& client = *services.client;
      services.account->scope().add(
          QStringLiteral("player"), account::UserScope::Player, &model,
          [autoQuality, &client, &model, serverAutoNext, applyAutoNext] {
            autoQuality->signedIn();
            *serverAutoNext = true;
            applyAutoNext();
            client.currentUser(&model, [serverAutoNext, applyAutoNext](api::Result<api::UserInfo> user) {
              if (!user) return;
              *serverAutoNext = user->enableNextEpisodeAutoPlay;
              applyAutoNext();
            });
          },
          [&model] { model.stop(); });
      // "Play next episode automatically" changed in Web: at once.
      if (services.socket != nullptr)
        QObject::connect(services.socket, &api::SessionSocket::userUpdated, &model,
                       [serverAutoNext, applyAutoNext](const api::UserInfo& user) {
                         *serverAutoNext = user.enableNextEpisodeAutoPlay;
                         applyAutoNext();
                       });
    }

    ui::Navigator& navigator = *services.navigator;
    navigator.registerPage(QStringLiteral("player"), QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Player/PlayerPage.qml")));
    if (services.libraryUi != nullptr) {
      services.libraryUi->setPlayHandler([&model, &navigator, &services](const QString& itemId, qint64 startTicks,
                                                                          const QString& mediaSourceId) {
        // In a group, Play starts the item for the group, as Web does: a
        // file opened beside it would not follow the group's commands. The
        // player shows once the group's item opens (installGroup).
        if (services.group != nullptr && services.group->inGroup()) {
          services.group->watchTogether(itemId, QString(), startTicks);
          return;
        }
        model.play(itemId, startTicks, mediaSourceId);
        navigator.navigate(QStringLiteral("player"));
      });
      // A collection's Play: its items one after another (alone; a group
      // plays the first one).
      services.libraryUi->setPlayListHandler([&model, &services](const QStringList& itemIds) {
        if (services.group != nullptr && services.group->inGroup()) return;
        model.setPlayList(itemIds);
      });
      // Live TV: on this device only, even in a group (no shared position
      // in a live stream; brief 3.7).
      services.libraryUi->setChannelHandler([&model, &navigator](const QString& channelId) {
        model.play(channelId, 0);
        navigator.navigate(QStringLiteral("player"));
      });
    }
  }

} // namespace jfd::desktop
