#include "jfd/ui/LibraryImageProvider.h"

#include <jfd/library/BlurHash.h>
#include <jfd/library/ImageCache.h>

#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace jfd::ui {

  namespace {

    // An image on screen, counted against the budget for as long as Qt
    // Quick keeps it.
    class CountedTextureFactory final : public QQuickTextureFactory {
    public:
      CountedTextureFactory(QImage image, std::shared_ptr<TextureBudget> budget)
          : m_image(std::move(image)), m_budget(std::move(budget)), m_bytes(m_image.sizeInBytes()) {
        m_budget->add(m_bytes);
      }
      ~CountedTextureFactory() override { m_budget->remove(m_bytes); }

      QSGTexture* createTexture(QQuickWindow* window) const override {
        return window->createTextureFromImage(m_image);
      }
      QSize textureSize() const override { return m_image.size(); }
      int textureByteCount() const override { return static_cast<int>(m_bytes); }
      QImage image() const override { return m_image; }

    private:
      QImage m_image;
      std::shared_ptr<TextureBudget> m_budget;
      qint64 m_bytes;
    };

    class Response;

    // Shared between the response (on Qt Quick's image loader thread) and
    // the cache callback (on the cache's thread). The response is deleted by
    // Qt Quick only after it has emitted finished(), which happens once,
    // under the lock.
    struct Shared {
      QMutex mutex;
      Response* response = nullptr;
      bool done = false;
      library::ImageCache::Ticket ticket = 0;
    };

    class Response final : public QQuickImageResponse {
    public:
      Response(std::shared_ptr<Shared> shared, std::shared_ptr<library::ImageCache::Gate> cache,
               std::shared_ptr<TextureBudget> budget)
          : m_shared(std::move(shared)), m_cache(std::move(cache)), m_budget(std::move(budget)) {
        m_shared->response = this;
      }
      ~Response() override {
        QMutexLocker lock(&m_shared->mutex);
        m_shared->response = nullptr;
      }

      QQuickTextureFactory* textureFactory() const override {
        return m_image.isNull() ? nullptr : new CountedTextureFactory(m_image, m_budget);
      }
      QString errorString() const override { return m_error; }

      void cancel() override {
        {
          QMutexLocker lock(&m_shared->mutex);
          if (m_shared->done) return;
          m_shared->done = true;
          m_error = QStringLiteral("Cancelled");
          Q_EMIT finished();
        }
        // The cache lives on another thread, and may be gone (the gate then
        // posts nothing); a request it has not started never reaches the
        // network.
        m_cache->post([shared = m_shared](library::ImageCache& cache) {
          library::ImageCache::Ticket ticket = 0;
          {
            QMutexLocker lock(&shared->mutex);
            ticket = shared->ticket;
          }
          if (ticket != 0) cache.cancel(ticket);
        });
      }

      // With the lock held.
      void complete(const QImage& image) {
        m_image = image;
        if (image.isNull()) m_error = QStringLiteral("The image could not be loaded");
        Q_EMIT finished();
      }

    private:
      std::shared_ptr<Shared> m_shared;
      std::shared_ptr<library::ImageCache::Gate> m_cache;
      std::shared_ptr<TextureBudget> m_budget;
      QImage m_image;
      QString m_error;
    };

  } // namespace

  QSize TextureBudget::allowedSize(QSize requested) const {
    const qint64 now = used();
    if (now < m_limit) return requested;
    const int divisor = now < m_limit + m_limit / 2 ? 2 : 4;
    return QSize(std::max(1, requested.width() / divisor),
                 std::max(1, requested.height() / divisor));
  }

  LibraryImageProvider::LibraryImageProvider(library::ImageCache& cache,
                                             std::shared_ptr<TextureBudget> budget, QSize maxSize)
      : m_cache(cache.gate()), m_budget(std::move(budget)), m_maxSize(maxSize) {}

  QString LibraryImageProvider::sourceFor(const QUrl& url) {
    if (url.isEmpty()) return {};
    return QStringLiteral("image://%1/%2")
        .arg(QLatin1String(Id),
             QString::fromLatin1(QUrl::toPercentEncoding(url.toString(QUrl::FullyEncoded))));
  }

  QQuickImageResponse* LibraryImageProvider::requestImageResponse(const QString& id,
                                                                  const QSize& requestedSize) {
    auto shared = std::make_shared<Shared>();
    auto* response = new Response(shared, m_cache, m_budget);

    const QUrl url(QUrl::fromPercentEncoding(id.toLatin1()), QUrl::StrictMode);
    // A missing dimension (sourceSize with only a width) is bounded by the
    // largest size instead.
    QSize size(requestedSize.width() > 0 ? std::min(requestedSize.width(), m_maxSize.width())
                                         : m_maxSize.width(),
               requestedSize.height() > 0 ? std::min(requestedSize.height(), m_maxSize.height())
                                          : m_maxSize.height());
    size = m_budget->allowedSize(size);

    const auto fail = [&] {
      QMutexLocker lock(&shared->mutex);
      shared->done = true;
      response->complete({});
    };
    if (!url.isValid() || url.isRelative()) {
      fail();
      return response;
    }

    const bool posted = m_cache->post([shared, url, size](library::ImageCache& cache) {
      {
        QMutexLocker lock(&shared->mutex);
        if (shared->done) return;
      }
      const auto ticket = cache.request(url, size, &cache, [shared](const QImage& image) {
        QMutexLocker lock(&shared->mutex);
        if (shared->done || shared->response == nullptr) return;
        shared->done = true;
        shared->response->complete(image);
      });
      QMutexLocker lock(&shared->mutex);
      shared->ticket = ticket;
    });
    // The cache is gone: nothing will answer.
    if (!posted) fail();
    return response;
  }

  QImage BlurHashImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    constexpr int LongSide = 32;
    int width = LongSide;
    int height = LongSide;
    if (requestedSize.width() > 0 && requestedSize.height() > 0) {
      if (requestedSize.width() >= requestedSize.height())
        height = std::max(1, LongSide * requestedSize.height() / requestedSize.width());
      else
        width = std::max(1, LongSide * requestedSize.width() / requestedSize.height());
    }
    const QString hash = QString::fromLatin1(QByteArray::fromHex(id.toLatin1()));
    QImage image = library::decodeBlurHash(hash, width, height);
    if (size) *size = image.size();
    return image;
  }

  QString BlurHashImageProvider::sourceFor(const QString& hash) {
    if (hash.isEmpty()) return {};
    return QStringLiteral("image://%1/%2").arg(QLatin1String(Id), QString::fromLatin1(hash.toLatin1().toHex()));
  }

} // namespace jfd::ui
