#pragma once

#include <QObject>

#include <cstdint>
#include <functional>
#include <optional>

namespace jfd::api {

  class JellyfinClient;

  // Measures how fast this server sends to the client (GET
  // Playback/BitrateTest, as the web client does before it picks a
  // quality). Downloads grow from 1 MB while each one is quick, so a slow
  // link spends little and a fast one is not cut short by latency. done gets
  // bits per second, or nothing when the server did not answer.
  void measureBitrate(JellyfinClient& client, QObject* context,
                      std::function<void(std::optional<std::int64_t>)> done);

  // The streaming limit "Auto" uses for a measured rate: 0 (no limit) on a
  // link fast enough for any file, otherwise 80% of it, so the stream keeps
  // a margin for other traffic and the rate's ups and downs.
  std::int64_t autoBitrateLimit(std::int64_t measuredBitsPerSecond);

  // At or above this rate "Auto" sets no limit (a home network).
  inline constexpr std::int64_t AutoUnlimitedFrom = 100'000'000;
  // The lowest limit "Auto" sets: below it the server's smallest
  // transcodes would not fit either.
  inline constexpr std::int64_t AutoMinimumLimit = 1'000'000;

} // namespace jfd::api
