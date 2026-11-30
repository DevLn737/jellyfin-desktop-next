#pragma once

#include "MpvHandle.h"
#include "RenderContextHolder.h"
#include "RenderStatus.h"

#include <QPointer>
#include <QQuickFramebufferObject>

#include <memory>

namespace jfd::media {

class MpvPlayer;

// Draws mpv's video into an OpenGL framebuffer texture that is an ordinary
// Qt Quick texture node, so QML can stack, clip and blur it like any item.
// All mpv render-context calls happen on the scene graph render thread.
class MpvVideoItem : public QQuickFramebufferObject
{
  Q_OBJECT
  Q_PROPERTY(jfd::media::MpvPlayer* player READ player WRITE setPlayer NOTIFY playerChanged)
  // Same interface as the Direct3D 11 item; the OpenGL path has no HDR output.
  Q_PROPERTY(bool hdrActive READ hdrActive CONSTANT)
  Q_PROPERTY(double sdrWhiteNits READ sdrWhiteNits CONSTANT)
  Q_PROPERTY(double displayPeakNits READ displayPeakNits CONSTANT)

public:
  explicit MpvVideoItem(QQuickItem* parent = nullptr);
  // Frees the render context on the window's render thread right away (see
  // RenderContextHolder).
  ~MpvVideoItem() override;

  MpvPlayer* player() const { return m_player; }
  void setPlayer(MpvPlayer* player);
  // The render context's description once it exists, or why it failed;
  // empty until then. Safe from any thread.
  QString rendererName() const { return m_status.renderer(); }
  QString renderFailure() const { return m_status.failure(); }
  // Render thread: records the outcome, then emits the matching signal.
  void reportRenderContextReady(const QString& renderer);
  void reportRenderError(const QString& message);

  MpvHandle handle() const;
  // Render thread, during sync: the renderer's render context.
  void setRenderContext(std::weak_ptr<RenderContextHolder> holder) { m_renderContext = std::move(holder); }
  bool hdrActive() const { return false; }
  double sdrWhiteNits() const { return 0; }
  double displayPeakNits() const { return 0; }

  Renderer* createRenderer() const override;

Q_SIGNALS:
  void playerChanged();
  // Emitted on the render thread after the first mpv render context is ready.
  void renderContextReady(QString glRenderer);
  void renderError(QString message);

private:
  QPointer<MpvPlayer> m_player;
  MpvHandle m_handle;
  RenderStatus m_status;
  std::weak_ptr<RenderContextHolder> m_renderContext;
};

}
