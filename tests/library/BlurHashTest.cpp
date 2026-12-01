#include <doctest/doctest.h>

#include <jfd/api/Models.h>
#include <jfd/library/BlurHash.h>
#include <jfd/library/ItemListModel.h>

#include <QJsonDocument>
#include <QUrl>

using jfd::library::decodeBlurHash;
using jfd::library::ItemListModel;

TEST_CASE("A BlurHash decodes to a blurred picture of the image's colours") {
  SUBCASE("A hash of only the average colour is that colour everywhere") {
    // rgb(0x20, 0x80, 0xC0), one component.
    const QImage image = decodeBlurHash(QStringLiteral("003yH0"), 4, 3);
    REQUIRE_FALSE(image.isNull());
    CHECK(image.size() == QSize(4, 3));
    for (int y = 0; y < 3; ++y)
      for (int x = 0; x < 4; ++x) CHECK(image.pixel(x, y) == qRgb(0x20, 0x80, 0xC0));
  }

  SUBCASE("A real hash from the server decodes at the size asked for") {
    const QImage image = decodeBlurHash(QStringLiteral("LEHV6nWB2yk8pyo0adR*.7kCMdnj"), 32, 20);
    REQUIRE_FALSE(image.isNull());
    CHECK(image.size() == QSize(32, 20));
    // Not one flat colour: the corners differ.
    CHECK(image.pixel(0, 0) != image.pixel(31, 19));
  }

  SUBCASE("Anything else is no picture") {
    CHECK(decodeBlurHash(QString(), 8, 8).isNull());
    CHECK(decodeBlurHash(QStringLiteral("00"), 8, 8).isNull());
    // The size says 4x3 components, the length says fewer.
    CHECK(decodeBlurHash(QStringLiteral("LEHV6nWB2yk8"), 8, 8).isNull());
    // A character outside the alphabet.
    CHECK(decodeBlurHash(QStringLiteral("003yH\""), 8, 8).isNull());
    CHECK(decodeBlurHash(QStringLiteral("003yH0"), 0, 8).isNull());
  }
}

TEST_CASE("A card's BlurHash is the one of the image tag it shows") {
  const QByteArray json = R"({
    "Id": "e1", "Name": "Episode", "Type": "Episode",
    "ImageTags": {"Primary": "p1"},
    "ParentThumbItemId": "s1", "ParentThumbImageTag": "t1",
    "ImageBlurHashes": {"Primary": {"p1": "003yH0"}, "Thumb": {"t1": "LEHV6nWB2yk8pyo0adR*.7kCMdnj"}}
  })";
  auto item = jfd::api::json::item(QJsonDocument::fromJson(json).object());
  REQUIRE(item);
  CHECK(item->blurHashes.size() == 2);

  ItemListModel model;
  model.setEntries({{*item, QUrl(QStringLiteral("https://server/Items/s1/Images/Thumb?tag=t1&maxWidth=400"))},
                    {*item, QUrl(QStringLiteral("https://server/Items/e1/Images/Primary?tag=p1"))},
                    {*item, QUrl(QStringLiteral("https://server/Items/e1/Images/Primary?tag=other"))}});
  const auto hashOf = [&](int row) {
    return model.data(model.index(row), ItemListModel::ImageBlurHashRole).toString();
  };
  CHECK(hashOf(0) == QStringLiteral("LEHV6nWB2yk8pyo0adR*.7kCMdnj"));
  CHECK(hashOf(1) == QStringLiteral("003yH0"));
  CHECK(hashOf(2).isEmpty());
}
