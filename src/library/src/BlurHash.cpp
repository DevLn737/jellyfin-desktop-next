#include <jfd/library/BlurHash.h>

#include <QList>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace jfd::library {

  namespace {

    constexpr char Alphabet[] =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz#$%*+,-.:;=?@[]^_{|}~";

    // The value of hash[from, from + length) in base 83; -1 on a character
    // outside the alphabet.
    int decode83(const QString& hash, qsizetype from, qsizetype length) {
      int value = 0;
      for (qsizetype i = from; i < from + length; ++i) {
        const QChar c = hash.at(i);
        int digit = -1;
        if (c.unicode() < 128)
          for (int d = 0; d < 83; ++d)
            if (Alphabet[d] == c.toLatin1()) {
              digit = d;
              break;
            }
        if (digit < 0) return -1;
        value = value * 83 + digit;
      }
      return value;
    }

    double srgbToLinear(int value) {
      const double v = value / 255.0;
      return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    }

    int linearToSrgb(double value) {
      const double v = std::clamp(value, 0.0, 1.0);
      const double s = v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
      return static_cast<int>(s * 255 + 0.5);
    }

    double signPow(double value, double exponent) {
      return std::copysign(std::pow(std::abs(value), exponent), value);
    }

    struct Colour {
      double r, g, b;
    };

  } // namespace

  QImage decodeBlurHash(const QString& hash, int width, int height, double punch) {
    if (hash.size() < 6 || width <= 0 || height <= 0) return {};
    const int sizeFlag = decode83(hash, 0, 1);
    if (sizeFlag < 0) return {};
    const int numY = sizeFlag / 9 + 1;
    const int numX = sizeFlag % 9 + 1;
    if (hash.size() != 4 + 2 * numX * numY) return {};

    const int quantisedMax = decode83(hash, 1, 1);
    if (quantisedMax < 0) return {};
    const double maxValue = (quantisedMax + 1) / 166.0 * punch;

    QList<Colour> colours(numX * numY);
    const int dc = decode83(hash, 2, 4);
    if (dc < 0) return {};
    colours[0] = {srgbToLinear(dc >> 16), srgbToLinear((dc >> 8) & 255), srgbToLinear(dc & 255)};
    for (int i = 1; i < numX * numY; ++i) {
      const int ac = decode83(hash, 4 + i * 2, 2);
      if (ac < 0) return {};
      const auto component = [&](int q) { return signPow((q - 9) / 9.0, 2.0) * maxValue; };
      colours[i] = {component(ac / (19 * 19)), component((ac / 19) % 19), component(ac % 19)};
    }

    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
      auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
      for (int x = 0; x < width; ++x) {
        Colour pixel{0, 0, 0};
        for (int j = 0; j < numY; ++j) {
          const double basisY = std::cos(std::numbers::pi * y * j / height);
          for (int i = 0; i < numX; ++i) {
            const double basis = std::cos(std::numbers::pi * x * i / width) * basisY;
            const Colour& c = colours[i + j * numX];
            pixel.r += c.r * basis;
            pixel.g += c.g * basis;
            pixel.b += c.b * basis;
          }
        }
        line[x] = qRgb(linearToSrgb(pixel.r), linearToSrgb(pixel.g), linearToSrgb(pixel.b));
      }
    }
    return image;
  }

} // namespace jfd::library
