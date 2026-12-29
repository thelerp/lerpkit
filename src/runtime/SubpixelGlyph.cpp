#include "SubpixelGlyph.hpp"

#include <QPoint>
#include <QQuickWindow>
#include <QSGTexture>
#include <QSize>
#include <QTransform>
#include <QVarLengthArray>

#include <QtGui/private/qfontengine_p.h>
#include <QtGui/private/qrawfont_p.h>
#include <QtQuick/private/qquickwindow_p.h>
#include <QtQuick/private/qsgcontext_p.h>
#include <QtQuick/private/qsgplaintexture_p.h>
#if defined(LERPKIT_HAS_FREETYPE_ENGINE)
#include <QtGui/private/qfontengine_ft_p.h>
#include FT_LCD_FILTER_H
#endif
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
#include <QVulkanFunctions>
#include <QVulkanInstance>
#endif

#include <cmath>
#include <memory>
#include <mutex>

namespace lerp::kit::runtime {

namespace {

#if defined(LERPKIT_HAS_FREETYPE_ENGINE)
// Ensures FreeType has a concrete RGB subpixel layout + LCD filter during Format_A32 rasterization
// when Fontconfig/QPA left subpixelType unset (e.g. default Wayland / offscreen platforms),
// while preserving any explicitly configured subpixel order (RGB/BGR/VRGB/VBGR) and restoring state.
// Serializes FreeType LCD state mutation and glyph rasterization with a mutex so concurrent
// windows/threads never race on shared QFontEngineFT state.
struct FreetypeLcdScope {
  // Pointer-to-member values have type `T QFontEngineFT::*`, avoiding any invalid downcast.
  struct Accessor : QFontEngineFT {
    static constexpr auto kSubpixel = &Accessor::subpixelType;
    static constexpr auto kLcdFilter = &Accessor::lcdFilterType;
  };

  static std::mutex& mutex() noexcept {
    static std::mutex s_mu;
    return s_mu;
  }

  // Declared first so lock is acquired before constructor body and released after destructor body.
  std::lock_guard<std::mutex> lock{mutex()};
  QFontEngineFT* ft = nullptr;
  QFontEngine::SubpixelAntialiasingType savedSubpixel = QFontEngine::Subpixel_None;
  int savedFilter = 0;

  explicit FreetypeLcdScope(QFontEngine* fe) {
    if (!fe || fe->type() != QFontEngine::Freetype) return;
    auto* engine = static_cast<QFontEngineFT*>(fe);
    auto& subpixel = engine->*Accessor::kSubpixel;
    auto& filter = engine->*Accessor::kLcdFilter;
    if (subpixel != QFontEngine::Subpixel_RGB &&
        subpixel != QFontEngine::Subpixel_BGR &&
        subpixel != QFontEngine::Subpixel_VRGB &&
        subpixel != QFontEngine::Subpixel_VBGR) {
      ft = engine;
      savedSubpixel = subpixel;
      savedFilter = filter;
      subpixel = QFontEngine::Subpixel_RGB;
      if (filter == FT_LCD_FILTER_NONE) {
        filter = FT_LCD_FILTER_DEFAULT;
      }
    }
  }

  ~FreetypeLcdScope() {
    if (ft) {
      ft->*Accessor::kSubpixel = savedSubpixel;
      ft->*Accessor::kLcdFilter = savedFilter;
    }
  }

  FreetypeLcdScope(const FreetypeLcdScope&) = delete;
  FreetypeLcdScope& operator=(const FreetypeLcdScope&) = delete;
};
#endif

} // namespace

bool isColorGlyph(const QRawFont& rawFont) noexcept {
  const QRawFontPrivate* priv = QRawFontPrivate::get(rawFont);
  const QFontEngine* fe = priv ? priv->fontEngine : nullptr;
  return fe && fe->glyphFormat == QFontEngine::Format_ARGB;
}

bool rhiSupportsDualSourceBlending(QRhi* rhi) noexcept {
  if (!rhi) return false;
  switch (rhi->backend()) {
  case QRhi::Vulkan: {
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
    if (const auto* nh = static_cast<const QRhiVulkanNativeHandles*>(rhi->nativeHandles())) {
      if (nh->physDev != VK_NULL_HANDLE && nh->inst) {
        if (QVulkanFunctions* f = nh->inst->functions()) {
          VkPhysicalDeviceFeatures features{};
          f->vkGetPhysicalDeviceFeatures(nh->physDev, &features);
          return features.dualSrcBlend == VK_TRUE;
        }
      }
    }
#endif
    return false;
  }
  case QRhi::D3D11:
  case QRhi::D3D12:
  case QRhi::Metal:
    return true;
  case QRhi::OpenGLES2:
  case QRhi::Null:
  default:
    // Qt's QRhiGles2 backend (both Desktop GL and GLES) does not implement Src1Color/OneMinusSrc1Color.
    return false;
  }
}

SubpixelGlyphBitmap rasterizeSubpixelGlyph(const QRawFont& rawFont,
                                           quint32 glyphId,
                                           qreal subPixelX,
                                           const QColor& fgColor,
                                           bool allowLcd) {
  SubpixelGlyphBitmap out;
  const QRawFontPrivate* priv = QRawFontPrivate::get(rawFont);
  QFontEngine* fe = priv ? priv->fontEngine : nullptr;

  if (fe && fe->glyphFormat == QFontEngine::Format_ARGB) {
    const glyph_metrics_t bb =
        fe->alphaMapBoundingBox(glyphId, QFixedPoint(), QTransform(), QFontEngine::Format_ARGB);
    QImage bmp = fe->bitmapForGlyph(glyphId, QFixedPoint(), QTransform(), fgColor);
    if (!bmp.isNull() && bmp.width() > 0 && bmp.height() > 0) {
      out.image = std::move(bmp);
      out.bearingX = static_cast<float>(std::floor(bb.x.toReal()));
      out.bearingY = static_cast<float>(std::floor(bb.y.toReal()));
      out.isColor = true;
      out.isLcd = false;
      out.valid = true;
    }
    return out;
  }

  if (allowLcd && fe && fe->glyphFormat != QFontEngine::Format_ARGB) {
#if defined(LERPKIT_HAS_FREETYPE_ENGINE)
    FreetypeLcdScope lcdScope(fe);
#endif
    const QFixedPoint sp = fe->supportsSubPixelPositions()
                               ? QFixedPoint(QFixed::fromReal(subPixelX), QFixed(0))
                               : QFixedPoint();
    const glyph_metrics_t bb =
        fe->alphaMapBoundingBox(glyphId, sp, QTransform(), QFontEngine::Format_A32);
    QImage bmp = fe->alphaRGBMapForGlyph(glyphId, sp, QTransform());
    if (!bmp.isNull() && bmp.width() > 0 && bmp.height() > 0 &&
        (bmp.format() == QImage::Format_RGB32 || bmp.format() == QImage::Format_ARGB32 ||
         bmp.format() == QImage::Format_ARGB32_Premultiplied)) {
      out.image = std::move(bmp);
      out.bearingX = static_cast<float>(std::floor(bb.x.toReal()));
      out.bearingY = static_cast<float>(std::floor(bb.y.toReal()));
      out.isColor = false;
      out.isLcd = true;
      out.valid = true;
      return out;
    }
  }

  if (fe && fe->glyphFormat != QFontEngine::Format_ARGB &&
      fe->glyphFormat != QFontEngine::Format_A32 &&
      fe->supportsSubPixelPositions()) {
    const QFixedPoint sp(QFixed::fromReal(subPixelX), QFixed(0));
    const glyph_metrics_t bb =
        fe->alphaMapBoundingBox(glyphId, sp, QTransform(), QFontEngine::Format_A8);
    QImage bmp = fe->alphaMapForGlyph(glyphId, sp);
    if (!bmp.isNull() && bmp.width() > 0 && bmp.height() > 0) {
      out.image = std::move(bmp);
      out.bearingX = static_cast<float>(std::floor(bb.x.toReal()));
      out.bearingY = static_cast<float>(std::floor(bb.y.toReal()));
      out.isColor = false;
      out.isLcd = false;
      out.valid = true;
      return out;
    }
  }

  const QRectF br = rawFont.boundingRect(glyphId);
  QImage bmp = rawFont.alphaMapForGlyph(glyphId, QRawFont::PixelAntialiasing);
  if (bmp.isNull() || bmp.width() <= 0 || bmp.height() <= 0) {
    return out;
  }
  out.image = std::move(bmp);
  out.bearingX = static_cast<float>(std::floor(br.x()));
  out.bearingY = static_cast<float>(std::floor(br.y()));
  out.isColor = false;
  out.isLcd = false;
  out.valid = true;
  return out;
}

QObject* renderContextObjectForWindow(QQuickWindow* window) noexcept {
  if (!window) return nullptr;
  auto* d = QQuickWindowPrivate::get(window);
  return d ? d->context : nullptr;
}

RenderContextAtlasHooks connectRenderContextAtlasHooks(
    QObject* renderContextObj,
    std::function<void()> onInvalidated,
    std::function<void()> onTrim) {
  RenderContextAtlasHooks hooks;
  auto* rc = qobject_cast<QSGRenderContext*>(renderContextObj);
  if (!rc) return hooks;

  if (onInvalidated) {
    hooks.invalidatedConn = QObject::connect(
        rc, &QSGRenderContext::invalidated, rc, onInvalidated,
        static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    hooks.destroyedConn = QObject::connect(
        rc, &QObject::destroyed, rc, std::move(onInvalidated), Qt::SingleShotConnection);
  }
  if (onTrim) {
    hooks.trimConn = QObject::connect(
        rc, &QSGRenderContext::releaseCachedResourcesRequested, rc, std::move(onTrim),
        Qt::DirectConnection);
  }
  return hooks;
}

QSGTexture* createRhiAtlasTexture(QRhi* rhi,
                                  QRhiResourceUpdateBatch* batch,
                                  int size) {
  if (!rhi || !batch || size <= 0) return nullptr;

  std::unique_ptr<QRhiTexture> rhiTex(rhi->newTexture(QRhiTexture::RGBA8, QSize(size, size), 1, {}));
  if (!rhiTex || !rhiTex->create()) return nullptr;

  // Clear the freshly allocated GPU atlas texture once to transparent black so glyph padding stays clean.
  QImage clearImg(size, size, QImage::Format_RGBA8888_Premultiplied);
  clearImg.fill(Qt::transparent);
  batch->uploadTexture(rhiTex.get(), clearImg);

  auto* sgTex = new QSGPlainTexture();
  sgTex->setTexture(rhiTex.release());
  sgTex->setTextureSize(QSize(size, size));
  sgTex->setOwnsTexture(true);
  sgTex->setHasAlphaChannel(true);

  // 1:1 physical-pixel rasterized glyphs use Nearest filtering (matching Qt NativeRendering)
  // so fractional HiDPI (1.25x/1.5x) never bilinear-blurs glyph stems.
  sgTex->setFiltering(QSGTexture::Nearest);
  sgTex->setMipmapFiltering(QSGTexture::None);
  sgTex->setHorizontalWrapMode(QSGTexture::ClampToEdge);
  sgTex->setVerticalWrapMode(QSGTexture::ClampToEdge);
  return sgTex;
}

void uploadRhiAtlasSubRects(QRhiTexture* texture,
                            QRhiResourceUpdateBatch* batch,
                            const AtlasSubRectUpload* uploads,
                            std::size_t count) {
  if (!texture || !batch || !uploads || count == 0) return;

  QVarLengthArray<QRhiTextureUploadEntry, 32> entries;
  entries.reserve(static_cast<qsizetype>(count));
  for (std::size_t i = 0; i < count; ++i) {
    const AtlasSubRectUpload& u = uploads[i];
    if (u.image.isNull() || u.image.width() <= 0 || u.image.height() <= 0) continue;
    QRhiTextureSubresourceUploadDescription sub(u.image);
    sub.setDestinationTopLeft(QPoint(u.dstX, u.dstY));
    entries.append(QRhiTextureUploadEntry(0, 0, sub));
  }
  if (entries.isEmpty()) return;

  QRhiTextureUploadDescription desc;
  desc.setEntries(entries.cbegin(), entries.cend());
  batch->uploadTexture(texture, desc);
}

} // namespace lerp::kit::runtime
