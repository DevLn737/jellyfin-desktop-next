#pragma once

#include <QImage>
#include <QString>

namespace jfd::library {

  // A BlurHash (https://blurha.sh) the server keeps for each image
  // (ImageBlurHashes): a few dozen characters that decode to a blurred,
  // coloured picture of it. Cards show it while the real image loads.
  //
  // Decodes `hash` into a `width` x `height` RGB image; a null image when
  // the hash is not a valid BlurHash. `punch` sharpens the colours (1 is
  // the reference decoder's look).
  QImage decodeBlurHash(const QString& hash, int width, int height, double punch = 1.0);

} // namespace jfd::library
