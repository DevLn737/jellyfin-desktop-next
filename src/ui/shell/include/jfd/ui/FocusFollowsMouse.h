#pragma once

#include <QObject>

namespace jfd::settings {
  class Settings;
}

namespace jfd::ui {

  // The experimental interface/focusFollowsMouse setting: when the mouse
  // comes back over one of the application's windows while another
  // application is active, that window is activated, without a click.
  //
  // On Windows the system refuses to hand the foreground to a window that
  // has not been clicked, so while the setting is on, Qt is told to force
  // the activation (AlwaysActivateWindow). On X11 the window manager is
  // asked through _NET_ACTIVE_WINDOW and may still say no; Wayland does not
  // let an application activate itself, so there it does nothing.
  class FocusFollowsMouse : public QObject {
    Q_OBJECT
  public:
    explicit FocusFollowsMouse(settings::Settings& settings, QObject* parent = nullptr);
    ~FocusFollowsMouse() override;

    bool enabled() const { return m_enabled; }

    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void apply();

    settings::Settings& m_settings;
    bool m_enabled = false;
    bool m_installed = false;
  };

} // namespace jfd::ui
