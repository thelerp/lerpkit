#pragma once

#include <QColor>
#include <QImage>
#include <QMetaObject>
#include <QRawFont>
#include <QtGlobal>

#include <cstddef>
#include <functional>

class QObject;
class QQuickWindow;
class QRhi;
class QRhiResourceUpdateBatch;
class QRhiTexture;
class QSGTexture;

namespace lerp::kit::runtime {

struct SubpixelGlyphBitmap {
  QImage image;
  float bearingX = 0.0f;
  float bearingY = 0.0f;
  bool isColor = false;
  bool isLcd = false;
  bool valid = false;
};

struct AtlasSubRectUpload {
  int dstX = 0;
  int dstY = 0;
  QImage image; // QImage::Format_RGBA8888_Premultiplied
};

struct RenderContextAtlasHooks {
  QMetaObject::Connection invalidatedConn;
  QMetaObject::Connection trimConn;
  QMetaObject::Connection destroyedConn;
};

[[nodiscard]] bool isColorGlyph(const QRawFont& rawFont) noexcept;
[[nodiscard]] bool rhiSupportsDualSourceBlending(QRhi* rhi) noexcept;

// Returns the QSGRenderContext (as QObject*) owning GPU resources for `window`.
// Under SharedRhiRenderLoop all windows share a single QSGRenderContext.
[[nodiscard]] QObject* renderContextObjectForWindow(QQuickWindow* window) noexcept;

// Connects direct cleanup/trim hooks on a QSGRenderContext returned by renderContextObjectForWindow().
[[nodiscard]] RenderContextAtlasHooks connectRenderContextAtlasHooks(
    QObject* renderContextObj,
    std::function<void()> onInvalidated,
    std::function<void()> onTrim);

[[nodiscard]] SubpixelGlyphBitmap rasterizeSubpixelGlyph(const QRawFont& rawFont,
                                                         quint32 glyphId,
                                                         qreal subPixelX,
                                                         const QColor& fgColor = QColor(),
                                                         bool allowLcd = false);

// Allocates a persistent RGBA8 QRhiTexture (size x size), clears it to transparent once on `batch`,
// and wraps it in an owning QSGTexture.
[[nodiscard]] QSGTexture* createRhiAtlasTexture(QRhi* rhi,
                                                QRhiResourceUpdateBatch* batch,
                                                int size);

// Uploads one or more tightly-packed RGBA8888_Premultiplied glyph sub-rects into an existing QRhiTexture.
void uploadRhiAtlasSubRects(QRhiTexture* texture,
                            QRhiResourceUpdateBatch* batch,
                            const AtlasSubRectUpload* uploads,
                            std::size_t count);

} // namespace lerp::kit::runtime
