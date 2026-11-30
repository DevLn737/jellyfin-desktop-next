#include "jfd/ui/FocusFollowsMouse.h"

#include <jfd/settings/CommonSections.h>
#include <jfd/settings/Settings.h>

#include <QEvent>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QWindow>

#ifdef Q_OS_WIN
#include <QtGui/private/qguiapplication_p.h>
#endif

Q_LOGGING_CATEGORY(lcFocusFollowsMouse, "jfd.ui.focusFollowsMouse")

namespace jfd::ui {

  namespace {
    void setForcedActivation([[maybe_unused]] bool on) {
#ifdef Q_OS_WIN
      using QNativeInterface::Private::QWindowsApplication;
      if (auto* windows = qGuiApp->nativeInterface<QWindowsApplication>()) {
        windows->setWindowActivationBehavior(on ? QWindowsApplication::AlwaysActivateWindow
                                                : QWindowsApplication::DefaultActivateWindow);
      }
#endif
    }
  } // namespace

  FocusFollowsMouse::FocusFollowsMouse(settings::Settings& settings, QObject* parent)
      : QObject(parent), m_settings(settings) {
    connect(&m_settings, &settings::Settings::valueChanged, this, [this](const QString& key) {
      if (key == settings::keys::FocusFollowsMouse) apply();
    });
    apply();
  }

  FocusFollowsMouse::~FocusFollowsMouse() {
    if (m_installed && qGuiApp != nullptr) {
      qGuiApp->removeEventFilter(this);
      setForcedActivation(false);
    }
  }

  void FocusFollowsMouse::apply() {
    m_enabled = m_settings.value(settings::keys::FocusFollowsMouse).toBool();
    if (qGuiApp == nullptr || m_enabled == m_installed) return;
    if (m_enabled) qGuiApp->installEventFilter(this);
    else qGuiApp->removeEventFilter(this);
    m_installed = m_enabled;
    setForcedActivation(m_enabled);
    qCInfo(lcFocusFollowsMouse) << "Focus follows the mouse:" << (m_enabled ? "on" : "off");
  }

  bool FocusFollowsMouse::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::Enter || !m_enabled) return false;
    auto* window = qobject_cast<QWindow*>(watched);
    // Only the application's own top-level windows, and only when another
    // application has the keyboard: moving between the app's windows or
    // over a menu changes nothing.
    if (window == nullptr || !window->isTopLevel() || !window->isVisible()) return false;
    if (window->visibility() == QWindow::Minimized) return false;
    if (window->type() == Qt::Popup || window->type() == Qt::ToolTip) return false;
    if (QGuiApplication::applicationState() == Qt::ApplicationActive) return false;
    // A drag that started elsewhere is not a return of the mouse.
    if (QGuiApplication::mouseButtons() != Qt::NoButton) return false;
    qCDebug(lcFocusFollowsMouse) << "Activating" << window->title();
    window->requestActivate();
    return false;
  }

} // namespace jfd::ui
