#pragma once

#include "RepaintRequest.h"

#include <QPointer>
#include <QQuickWindow>
#include <QRunnable>

#include <mpv/render.h>

#include <memory>

namespace jfd::media {

// A video node's mpv render context (and the repaint request its update
// callback uses), shared with the item that made the node.
//
// The node frees the context when the scene graph deletes it, but a window
// deletes the nodes of removed items only in its next sync. A window that
// hides right after its video item goes away (leaving picture in picture)
// never syncs again, and mpv allows one render context per core: the video
// item in the other window could not get one and stayed black. So the item,
// when it is destroyed, frees the context on its window's render thread at
// once (releaseSoon), ahead of anything that stops the window rendering.
//
// Every call except releaseSoon() happens on the render thread (the GUI
// thread with a non-threaded render loop), so the holder needs no lock.
class RenderContextHolder
{
public:
  RenderContextHolder() = default;
  RenderContextHolder(const RenderContextHolder&) = delete;
  RenderContextHolder& operator=(const RenderContextHolder&) = delete;
  ~RenderContextHolder() { release(); }

  mpv_render_context* context() const { return m_context; }
  // Takes ownership of a created context and wires its update callback to
  // the request (which it owns too).
  void set(mpv_render_context* context, RepaintRequest* repaint)
  {
    release();
    m_context = context;
    m_repaint = repaint;
    mpv_render_context_set_update_callback(m_context, [](void* request) {
      static_cast<RepaintRequest*>(request)->request();
    }, m_repaint);
  }
  // Frees the context; the node then draws nothing more.
  void release()
  {
    if (m_context)
    {
      mpv_render_context_set_update_callback(m_context, nullptr, nullptr);
      mpv_render_context_free(m_context);
      m_context = nullptr;
    }
    delete m_repaint;
    m_repaint = nullptr;
  }

  // GUI thread: frees the holder's context on the window's render thread at
  // its next opportunity, before an obscure or hide that the GUI thread
  // posts after this call. With a non-threaded render loop it happens right
  // away. A window that shows nothing has no render thread to run it on;
  // there the node frees the context when its scene graph goes away.
  static void releaseSoon(QQuickWindow* window, const std::weak_ptr<RenderContextHolder>& holder)
  {
    if (!window || holder.expired())
      return;
    window->scheduleRenderJob(QRunnable::create([holder] {
      if (const auto alive = holder.lock())
        alive->release();
    }), QQuickWindow::NoStage);
  }

private:
  mpv_render_context* m_context = nullptr;
  RepaintRequest* m_repaint = nullptr;
};

}
