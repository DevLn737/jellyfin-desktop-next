#include <jfd/api/BitrateTest.h>

#include <jfd/api/JellyfinClient.h>

#include <QElapsedTimer>
#include <QPointer>

#include <algorithm>
#include <array>
#include <memory>

namespace jfd::api {

  namespace {
    // Each step runs when the one before took less than StepWhenUnderMs.
    constexpr std::array<std::int64_t, 3> Sizes{1'000'000, 4'000'000, 16'000'000};
    constexpr qint64 StepWhenUnderMs = 1'000;
    constexpr int TimeoutMs = 20'000;

    struct Run {
      JellyfinClient* client = nullptr;
      QPointer<QObject> context;
      std::function<void(std::optional<std::int64_t>)> done;
      std::optional<std::int64_t> best;
      std::size_t step = 0;
    };

    void next(const std::shared_ptr<Run>& run) {
      if (!run->context) return;
      const std::int64_t size = Sizes[run->step];
      auto timer = std::make_shared<QElapsedTimer>();
      timer->start();
      run->client->rawRequest(
          JellyfinClient::Method::Get, QStringLiteral("/Playback/BitrateTest?size=%1").arg(size), {},
          run->context, [run, size, timer](int status, const QByteArray& body) {
            const qint64 elapsedMs = std::max<qint64>(1, timer->elapsed());
            if (status != 200 || body.size() < size) {
              run->done(run->best);
              return;
            }
            run->best = static_cast<std::int64_t>(body.size()) * 8 * 1000 / elapsedMs;
            ++run->step;
            if (elapsedMs >= StepWhenUnderMs || run->step >= Sizes.size()) {
              run->done(run->best);
              return;
            }
            next(run);
          },
          TimeoutMs);
    }
  } // namespace

  void measureBitrate(JellyfinClient& client, QObject* context,
                      std::function<void(std::optional<std::int64_t>)> done) {
    auto run = std::make_shared<Run>();
    run->client = &client;
    run->context = context;
    run->done = std::move(done);
    next(run);
  }

  std::int64_t autoBitrateLimit(std::int64_t measured) {
    if (measured <= 0) return 0;
    if (measured >= AutoUnlimitedFrom) return 0;
    return std::max(AutoMinimumLimit, measured / 10 * 8);
  }

} // namespace jfd::api
