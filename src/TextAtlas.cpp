#include "TextAtlas.hpp"
#include "PrivateHelpers.hpp"
#include "SubpixelGlyph.hpp"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImage>
#include <QPointer>
#include <QQuickWindow>
#include <QRawFont>
#include <QScreen>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGMaterialShader>
#include <QSGTexture>
#include <QTextLayout>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace lerp::kit::detail {

namespace {

constexpr int kInitialAtlasSize = 1024;
constexpr int kMaxAtlasSize = 2048;

struct GlyphKey {
  std::string family;
  std::string style;
  int pixelSize100 = 0; // physical pixelSize * 100
  int weight = 400;
  int italic = 0;
  int opsz10 = -1;
  int subBin = 0;              // 0..3 quarter-pixel horizontal bin (0 for color glyphs)
  int lcd = 0;                 // 1 = RGB LCD subpixel mask (Format_A32), 0 = grayscale/color
  std::uint32_t colorRgba = 0; // fgColor.rgba() for color glyphs, 0 for monochrome
  quint32 glyphId = 0;

  bool operator==(const GlyphKey&) const = default;
};

struct GlyphKeyHash {
  std::size_t operator()(const GlyphKey& k) const noexcept {
    std::size_t h = std::hash<std::string>{}(k.family);
    auto mix = [&](std::size_t v) noexcept {
      h ^= v + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) + (h << 6u) + (h >> 2u);
    };
    mix(std::hash<std::string>{}(k.style));
    mix(static_cast<std::size_t>(static_cast<std::uint32_t>(k.pixelSize100)));
    mix(static_cast<std::size_t>(static_cast<std::uint32_t>(k.weight)));
    mix(static_cast<std::size_t>(static_cast<std::uint32_t>(k.italic)));
    mix(static_cast<std::size_t>(static_cast<std::uint32_t>(k.opsz10)));
    mix(static_cast<std::size_t>(static_cast<std::uint32_t>(k.subBin)));
    mix(static_cast<std::size_t>(static_cast<std::uint32_t>(k.lcd)));
    mix(static_cast<std::size_t>(k.colorRgba));
    mix(static_cast<std::size_t>(k.glyphId));
    return h;
  }
};

struct AtlasGlyph {
  float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
  float bearingX = 0.0f; // physical pixels
  float bearingY = 0.0f; // physical pixels
  int width = 0;         // physical pixels
  int height = 0;        // physical pixels
  bool isColor = false;
  bool isLcd = false;
  bool valid = false;
};

[[nodiscard]] bool envAllowsLcd() noexcept {
  static const bool s_allow = (qgetenv("LERPKIT_LCD_TEXT") != QByteArrayLiteral("0"));
  return s_allow;
}

[[nodiscard]] bool hasLayeredAncestor(const QQuickItem* item) {
  for (const QQuickItem* cur = item; cur != nullptr; cur = cur->parentItem()) {
    if (cur->isTextureProvider()) return true;
  }
  return false;
}

int extractOpsz10(const QFont& f) {
  constexpr QFont::Tag kOpsz("opsz");
  if (!f.isVariableAxisSet(kOpsz)) return -1;
  return static_cast<int>(std::lround(f.variableAxisValue(kOpsz) * 10.0f));
}

QString prepareLayoutString(const QString& text) {
  if (!text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'))) {
    return text;
  }
  QString out;
  out.reserve(text.size());
  for (qsizetype i = 0; i < text.size(); ++i) {
    const QChar c = text[i];
    if (c == QLatin1Char('\r')) {
      if (i + 1 < text.size() && text[i + 1] == QLatin1Char('\n')) ++i;
      out.append(QChar::LineSeparator);
    } else if (c == QLatin1Char('\n')) {
      out.append(QChar::LineSeparator);
    } else {
      out.append(c);
    }
  }
  return out;
}

class GlyphAtlasCache {
public:
  GlyphAtlasCache()
      : m_atlasSize(kInitialAtlasSize) {
    m_shelfX = 4;
    m_shelfY = 1;
    m_shelfH = 4;
  }

  ~GlyphAtlasCache() {
    m_pendingUploads.clear();
    m_retired.clear();
    m_texture.reset();
  }

  void trimRetired() {
    m_retired.clear();
    m_readyToTrimRetired->store(false, std::memory_order_release);
  }

  std::uint64_t generation() const noexcept { return m_generation; }

  void registerClient(TextItem* item) {
    if (!item) return;
    // Periodically prune dead QPointer entries
    if (m_clients.size() > 64) {
      m_clients.erase(std::remove_if(m_clients.begin(), m_clients.end(),
                                     [](const QPointer<TextItem>& p) { return p.isNull(); }),
                      m_clients.end());
    }
    for (const auto& c : m_clients) {
      if (c.data() == item) return;
    }
    m_clients.emplace_back(item);
  }

  const AtlasGlyph& resolve(const QRawFont& rf, quint32 glyphId, int subBin, int opsz10,
                            const QColor& fgColor, bool allowLcd) {
    const qreal physSize = std::max<qreal>(1.0, rf.pixelSize());
    const bool isColor = runtime::isColorGlyph(rf);
    const int bin = isColor ? 0 : std::clamp(subBin, 0, 3);
    const bool reqLcd = (!isColor && allowLcd);
    const std::uint32_t colorKey = isColor ? static_cast<std::uint32_t>(fgColor.rgba()) : 0u;
    GlyphKey key{
        rf.familyName().toStdString(),
        rf.styleName().toStdString(),
        static_cast<int>(std::lround(physSize * 100.0)),
        rf.weight(),
        rf.style() != QFont::StyleNormal ? 1 : 0,
        opsz10,
        bin,
        reqLcd ? 1 : 0,
        colorKey,
        glyphId,
    };

    if (auto it = m_glyphs.find(key); it != m_glyphs.end()) {
      return it->second;
    }

    runtime::SubpixelGlyphBitmap rast = runtime::rasterizeSubpixelGlyph(
        rf, glyphId, static_cast<qreal>(bin) * 0.25, fgColor, reqLcd);

    AtlasGlyph entry{};
    if (!rast.valid) {
      return m_glyphs.emplace(std::move(key), entry).first->second;
    }
    const QImage& bmp = rast.image;

    const int gw = bmp.width();
    const int gh = bmp.height();
    const int pad = 1;

    if (gw + 4 + pad > kMaxAtlasSize || gh + pad * 2 > kMaxAtlasSize) {
      return m_glyphs.emplace(std::move(key), entry).first->second;
    }

    // Shelf allocation
    if (m_shelfX + gw + pad > m_atlasSize) {
      m_shelfX = 1;
      m_shelfY += m_shelfH + pad;
      m_shelfH = 0;
    }
    if (m_shelfY + gh + pad > m_atlasSize || m_shelfX + gw + pad > m_atlasSize) {
      if (m_atlasSize < kMaxAtlasSize) {
        // Grow atlas 1024 -> 2048 on demand (4x capacity for font pickers / large CJK sets).
        m_atlasSize = kMaxAtlasSize;
      }
      m_glyphs.clear();
      m_pendingUploads.clear();
      m_needsRecreate = true;
      m_shelfX = 4;
      m_shelfY = 1;
      m_shelfH = 4;
      ++m_generation;
      notifyClientsAtlasReset();
    }

    const int dstX = m_shelfX;
    const int dstY = m_shelfY;
    m_shelfX += gw + pad;
    m_shelfH = std::max(m_shelfH, gh);

    QImage glyphRgba;
    const QImage::Format fmt = bmp.format();
    entry.isColor = rast.isColor;
    entry.isLcd = rast.isLcd;
    if (rast.isColor) {
      glyphRgba = (fmt == QImage::Format_RGBA8888_Premultiplied)
                      ? std::move(rast.image)
                      : bmp.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    } else if (rast.isLcd) {
      // SubpixelGlyph guarantees RGB32/ARGB32/ARGB32_Premultiplied whenever isLcd is true.
      glyphRgba = QImage(gw, gh, QImage::Format_RGBA8888_Premultiplied);
      for (int y = 0; y < gh; ++y) {
        const auto* src = reinterpret_cast<const QRgb*>(bmp.constScanLine(y));
        uchar* dst = glyphRgba.scanLine(y);
        for (int x = 0; x < gw; ++x) {
          const uchar r = static_cast<uchar>(qRed(src[x]));
          const uchar g = static_cast<uchar>(qGreen(src[x]));
          const uchar b = static_cast<uchar>(qBlue(src[x]));
          dst[x * 4 + 0] = r;
          dst[x * 4 + 1] = g;
          dst[x * 4 + 2] = b;
          dst[x * 4 + 3] = std::max({r, g, b});
        }
      }
    } else if (fmt == QImage::Format_Alpha8 || fmt == QImage::Format_Grayscale8) {
      glyphRgba = QImage(gw, gh, QImage::Format_RGBA8888_Premultiplied);
      for (int y = 0; y < gh; ++y) {
        const uchar* src = bmp.constScanLine(y);
        uchar* dst = glyphRgba.scanLine(y);
        for (int x = 0; x < gw; ++x) {
          const uchar a = src[x];
          dst[x * 4 + 0] = a;
          dst[x * 4 + 1] = a;
          dst[x * 4 + 2] = a;
          dst[x * 4 + 3] = a;
        }
      }
    } else if (fmt == QImage::Format_Indexed8) {
      glyphRgba = QImage(gw, gh, QImage::Format_RGBA8888_Premultiplied);
      const auto table = bmp.colorTable();
      for (int y = 0; y < gh; ++y) {
        const uchar* src = bmp.constScanLine(y);
        uchar* dst = glyphRgba.scanLine(y);
        for (int x = 0; x < gw; ++x) {
          const uchar a = (static_cast<qsizetype>(src[x]) < table.size())
                              ? static_cast<uchar>(qGray(table[src[x]]))
                              : src[x];
          dst[x * 4 + 0] = a;
          dst[x * 4 + 1] = a;
          dst[x * 4 + 2] = a;
          dst[x * 4 + 3] = a;
        }
      }
    } else if (fmt == QImage::Format_Mono || fmt == QImage::Format_MonoLSB) {
      glyphRgba = QImage(gw, gh, QImage::Format_RGBA8888_Premultiplied);
      const bool lsb = (fmt == QImage::Format_MonoLSB);
      for (int y = 0; y < gh; ++y) {
        const uchar* src = bmp.constScanLine(y);
        uchar* dst = glyphRgba.scanLine(y);
        for (int x = 0; x < gw; ++x) {
          const uchar byte = src[x >> 3];
          const int shift = lsb ? (x & 7) : (7 - (x & 7));
          const uchar a = ((byte >> shift) & 1u) ? 255u : 0u;
          dst[x * 4 + 0] = a;
          dst[x * 4 + 1] = a;
          dst[x * 4 + 2] = a;
          dst[x * 4 + 3] = a;
        }
      }
    } else {
      const QImage argb = bmp.convertToFormat(QImage::Format_ARGB32);
      const bool useAlpha = bmp.hasAlphaChannel();
      glyphRgba = QImage(gw, gh, QImage::Format_RGBA8888_Premultiplied);
      for (int y = 0; y < gh; ++y) {
        const auto* src = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        uchar* dst = glyphRgba.scanLine(y);
        for (int x = 0; x < gw; ++x) {
          const uchar a = useAlpha ? static_cast<uchar>(qAlpha(src[x]))
                                   : static_cast<uchar>(qGray(src[x]));
          dst[x * 4 + 0] = a;
          dst[x * 4 + 1] = a;
          dst[x * 4 + 2] = a;
          dst[x * 4 + 3] = a;
        }
      }
    }

    m_pendingUploads.push_back(runtime::AtlasSubRectUpload{dstX, dstY, std::move(glyphRgba)});

    const float invSize = 1.0f / static_cast<float>(m_atlasSize);
    entry.u0 = static_cast<float>(dstX) * invSize;
    entry.v0 = static_cast<float>(dstY) * invSize;
    entry.u1 = static_cast<float>(dstX + gw) * invSize;
    entry.v1 = static_cast<float>(dstY + gh) * invSize;
    entry.bearingX = rast.bearingX;
    entry.bearingY = rast.bearingY;
    entry.width = gw;
    entry.height = gh;
    entry.valid = true;

    return m_glyphs.emplace(std::move(key), entry).first->second;
  }

  QSGTexture* syncGpuTexture(QRhi* rhi, QRhiResourceUpdateBatch* batch) {
    if (!rhi || !batch) {
      return m_texture.get();
    }
    if (!m_retired.empty() && !m_needsRecreate &&
        m_readyToTrimRetired->exchange(false, std::memory_order_acq_rel)) {
      m_retired.clear();
    }
    if (!m_texture || m_needsRecreate) {
      std::unique_ptr<QSGTexture> fresh(
          runtime::createRhiAtlasTexture(rhi, batch, m_atlasSize));
      if (!fresh) {
        m_needsRecreate = true;
        return m_texture.get();
      }
      if (m_texture) {
        // Keep only the immediately previous texture alive until the next frame
        // after notifyClientsAtlasReset() re-emits UVs for the new generation.
        m_retired.clear();
        m_retired.push_back(std::move(m_texture));
        m_readyToTrimRetired->store(false, std::memory_order_release);
      }
      m_texture = std::move(fresh);
      m_needsRecreate = false;
    }
    if (!m_pendingUploads.empty() && m_texture) {
      if (QRhiTexture* rhiTex = m_texture->rhiTexture()) {
        runtime::uploadRhiAtlasSubRects(rhiTex, batch, m_pendingUploads.data(),
                                        m_pendingUploads.size());
        m_pendingUploads.clear();
      }
    }
    return m_texture.get();
  }

private:
  void notifyClientsAtlasReset() {
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) {
      m_readyToTrimRetired->store(true, std::memory_order_release);
      return;
    }
    // Queue updates safely on the GUI thread so every TextItem re-emits UVs for the new atlas generation.
    std::vector<QPointer<TextItem>> copy = m_clients;
    std::shared_ptr<std::atomic<bool>> trimFlag = m_readyToTrimRetired;
    QMetaObject::invokeMethod(app, [copy = std::move(copy), trimFlag = std::move(trimFlag)]() {
      for (const auto& item : copy) {
        if (item) item->update();
      }
      trimFlag->store(true, std::memory_order_release);
    }, Qt::QueuedConnection);
  }

  int m_atlasSize = kInitialAtlasSize;
  std::unique_ptr<QSGTexture> m_texture;
  std::vector<std::unique_ptr<QSGTexture>> m_retired;
  std::vector<runtime::AtlasSubRectUpload> m_pendingUploads;
  std::vector<QPointer<TextItem>> m_clients;
  std::unordered_map<GlyphKey, AtlasGlyph, GlyphKeyHash> m_glyphs;
  int m_shelfX = 0;
  int m_shelfY = 0;
  int m_shelfH = 0;
  std::uint64_t m_generation = 1;
  std::shared_ptr<std::atomic<bool>> m_readyToTrimRetired = std::make_shared<std::atomic<bool>>(false);
  bool m_needsRecreate = true;
};

GlyphAtlasCache* atlasForWindow(QQuickWindow* win) {
  if (!win) return nullptr;
  QObject* rcObj = runtime::renderContextObjectForWindow(win);
  QObject* const key = rcObj ? rcObj : static_cast<QObject*>(win);

  static std::mutex s_mu;
  static std::unordered_map<QObject*, GlyphAtlasCache*> s_caches;
  {
    std::lock_guard<std::mutex> lk(s_mu);
    if (auto it = s_caches.find(key); it != s_caches.end()) {
      return it->second;
    }
  }
  auto* cache = new GlyphAtlasCache();
  {
    std::lock_guard<std::mutex> lk(s_mu);
    s_caches[key] = cache;
  }

  auto hooks = std::make_shared<runtime::RenderContextAtlasHooks>();
  auto releaseAtlas = [key, cache, hooks]() {
    QObject::disconnect(hooks->invalidatedConn);
    QObject::disconnect(hooks->trimConn);
    QObject::disconnect(hooks->destroyedConn);
    GlyphAtlasCache* dead = nullptr;
    {
      std::lock_guard<std::mutex> lk(s_mu);
      if (auto it = s_caches.find(key); it != s_caches.end() && it->second == cache) {
        dead = it->second;
        s_caches.erase(it);
      }
    }
    delete dead;
  };

  if (rcObj) {
    auto trimAtlas = [key, cache]() {
      std::lock_guard<std::mutex> lk(s_mu);
      if (auto it = s_caches.find(key); it != s_caches.end() && it->second == cache) {
        cache->trimRetired();
      }
    };
    *hooks = runtime::connectRenderContextAtlasHooks(rcObj, std::move(releaseAtlas), std::move(trimAtlas));
  } else {
    hooks->invalidatedConn = QObject::connect(
        win, &QQuickWindow::sceneGraphInvalidated, win, releaseAtlas,
        static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    hooks->destroyedConn = QObject::connect(
        win, &QObject::destroyed, win, std::move(releaseAtlas), Qt::SingleShotConnection);
  }
  return cache;
}

struct TextAtlasVertex {
  float x, y;          // loc 0: qt_VertexPosition
  float u, v;          // loc 1: aUv
  float r, g, b, a;    // loc 2: aColor (premultiplied RGBA)
  float colorMode;     // loc 3: aColorMode
};
static_assert(sizeof(TextAtlasVertex) == 9 * sizeof(float),
              "TextAtlasVertex must be tightly packed (36 bytes)");

const QSGGeometry::AttributeSet& textAtlasAttributes() noexcept {
  static const QSGGeometry::Attribute kAttrs[] = {
      QSGGeometry::Attribute::createWithAttributeType(0, 2, QSGGeometry::FloatType, QSGGeometry::PositionAttribute),
      QSGGeometry::Attribute::createWithAttributeType(1, 2, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
      QSGGeometry::Attribute::createWithAttributeType(2, 4, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
      QSGGeometry::Attribute::createWithAttributeType(3, 1, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
  };
  static const QSGGeometry::AttributeSet kSet = {4, static_cast<int>(sizeof(TextAtlasVertex)), kAttrs};
  return kSet;
}

class TextAtlasMaterial;

class TextAtlasShader : public QSGMaterialShader {
public:
  explicit TextAtlasShader(
      const QString& fragPath = QStringLiteral(":/lerpkit/shaders/text_atlas.frag.qsb")) {
    setShaderFileName(VertexStage, QStringLiteral(":/lerpkit/shaders/text_atlas.vert.qsb"));
    setShaderFileName(FragmentStage, fragPath);
  }

  bool updateUniformData(RenderState& state, QSGMaterial*, QSGMaterial* oldMat) override {
    bool changed = false;
    QByteArray* buf = state.uniformData();
    if (!buf || buf->size() < 80) return false;
    if (state.isMatrixDirty()) {
      const QMatrix4x4 m = state.combinedMatrix();
      std::memcpy(buf->data(), m.constData(), 64);
      changed = true;
    }

    const QRect vp = state.viewportRect();
    const float vpSize[2] = {static_cast<float>(vp.width()), static_cast<float>(vp.height())};
    if (!oldMat || state.isMatrixDirty() || std::memcmp(buf->constData() + 64, vpSize, 8) != 0) {
      std::memcpy(buf->data() + 64, vpSize, 8);
      changed = true;
    }

    if (state.isOpacityDirty()) {
      const float opacity = state.opacity();
      std::memcpy(buf->data() + 72, &opacity, 4);
      changed = true;
    }

    const QMatrix4x4 mv = state.modelViewMatrix();
    const bool pureTranslation2D =
        std::abs(mv(0, 0) - 1.0f) < 1e-4f &&
        std::abs(mv(1, 1) - 1.0f) < 1e-4f &&
        std::abs(mv(0, 1)) < 1e-4f &&
        std::abs(mv(1, 0)) < 1e-4f &&
        std::abs(mv(2, 0)) < 1e-4f &&
        std::abs(mv(2, 1)) < 1e-4f &&
        std::abs(mv(3, 0)) < 1e-4f &&
        std::abs(mv(3, 1)) < 1e-4f;
    const float snap = pureTranslation2D ? 1.0f : 0.0f;
    if (!oldMat || state.isMatrixDirty() || std::memcmp(buf->constData() + 76, &snap, 4) != 0) {
      std::memcpy(buf->data() + 76, &snap, 4);
      changed = true;
    }
    return changed;
  }

  void updateSampledImage(RenderState& state, int binding, QSGTexture** texture,
                          QSGMaterial* newMat, QSGMaterial*) override;
};

class TextAtlasLcdShader final : public TextAtlasShader {
public:
  TextAtlasLcdShader()
      : TextAtlasShader(QStringLiteral(":/lerpkit/shaders/text_atlas_lcd.frag.qsb")) {
    setFlag(QSGMaterialShader::UpdatesGraphicsPipelineState, true);
  }

  bool updateGraphicsPipelineState(RenderState&, GraphicsPipelineState* ps,
                                   QSGMaterial*, QSGMaterial*) override {
    ps->blendEnable = true;
    ps->srcColor = GraphicsPipelineState::One;
    ps->dstColor = GraphicsPipelineState::OneMinusSrc1Color;
    ps->separateBlendFactors = true;
    ps->srcAlpha = GraphicsPipelineState::One;
    ps->dstAlpha = GraphicsPipelineState::OneMinusSrc1Alpha;
    return true;
  }
};

class TextAtlasMaterial final : public QSGMaterial {
public:
  TextAtlasMaterial(GlyphAtlasCache* atlas, bool useDualSource)
      : m_atlas(atlas)
      , m_useDualSource(useDualSource) {
    setFlag(Blending, true);
    setFlag(RequiresFullMatrix, false);
  }

  QSGMaterialType* type() const override {
    static QSGMaterialType s_typeStandard;
    static QSGMaterialType s_typeLcd;
    return m_useDualSource ? &s_typeLcd : &s_typeStandard;
  }

  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override {
    if (m_useDualSource) return new TextAtlasLcdShader();
    return new TextAtlasShader();
  }

  int compare(const QSGMaterial* other) const override {
    const auto* o = static_cast<const TextAtlasMaterial*>(other);
    if (m_useDualSource != o->m_useDualSource) {
      return m_useDualSource ? 1 : -1;
    }
    if (m_atlas == o->m_atlas) return 0;
    return m_atlas < o->m_atlas ? -1 : 1;
  }

  GlyphAtlasCache* atlas() const noexcept { return m_atlas; }
  bool useDualSource() const noexcept { return m_useDualSource; }

private:
  GlyphAtlasCache* m_atlas = nullptr;
  bool m_useDualSource = false;
};

void TextAtlasShader::updateSampledImage(RenderState& state, int binding, QSGTexture** texture,
                                         QSGMaterial* newMat, QSGMaterial*) {
  if (binding != 1 || !newMat) return;
  auto* mat = static_cast<TextAtlasMaterial*>(newMat);
  if (GlyphAtlasCache* atlas = mat->atlas()) {
    if (QSGTexture* tex = atlas->syncGpuTexture(state.rhi(), state.resourceUpdateBatch())) {
      *texture = tex;
    }
  }
}

class TextAtlasSGNode final : public QSGGeometryNode {
public:
  TextAtlasSGNode(GlyphAtlasCache* atlas, bool useDualSource)
      : m_mat(atlas, useDualSource) {
    auto* geom = new QSGGeometry(textAtlasAttributes(), 0, 0, QSGGeometry::UnsignedShortType);
    geom->setDrawingMode(QSGGeometry::DrawTriangles);
    setGeometry(geom);
    setFlag(QSGNode::OwnsGeometry, true);
    setMaterial(&m_mat);
    setFlag(QSGNode::OwnsMaterial, false);
  }

  GlyphAtlasCache* atlas() const noexcept { return m_mat.atlas(); }
  bool useDualSource() const noexcept { return m_mat.useDualSource(); }

  void setQuads(const std::vector<TextAtlasVertex>& verts) {
    // Clamp safely within 16-bit index space (max 16,383 glyphs per single TextItem)
    const int quadCount = std::min(static_cast<int>(verts.size() / 4), 16383);
    const int vCount = quadCount * 4;
    const int iCount = quadCount * 6;
    QSGGeometry* g = geometry();
    g->allocate(vCount, iCount);
    if (vCount > 0) {
      std::memcpy(g->vertexData(), verts.data(), static_cast<std::size_t>(vCount) * sizeof(TextAtlasVertex));
      auto* idx = g->indexDataAsUShort();
      for (int q = 0; q < quadCount; ++q) {
        const auto base = static_cast<quint16>(q * 4);
        idx[q * 6 + 0] = base + 0;
        idx[q * 6 + 1] = base + 1;
        idx[q * 6 + 2] = base + 2;
        idx[q * 6 + 3] = base + 0;
        idx[q * 6 + 4] = base + 2;
        idx[q * 6 + 5] = base + 3;
      }
    }
    markDirty(QSGNode::DirtyGeometry);
  }

private:
  TextAtlasMaterial m_mat;
};

} // namespace

qreal effectiveTextDpr(const QQuickItem* item) noexcept {
  if (item && item->window()) {
    const qreal dpr = std::max(item->window()->effectiveDevicePixelRatio(),
                               item->window()->devicePixelRatio());
    if (dpr > 0.0) return std::max<qreal>(1.0, dpr);
  }
  if (QScreen* sc = QGuiApplication::primaryScreen()) {
    const qreal dpr = sc->devicePixelRatio();
    if (dpr > 0.0) return std::max<qreal>(1.0, dpr);
  }
  return 1.0;
}

QFont makePhysicalFont(const QFont& logicalFont, qreal dpr) {
  QFont f = logicalFont;
  if (dpr <= 1.0 + 1e-3) return f;
  if (f.pixelSize() > 0) {
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(static_cast<qreal>(f.pixelSize()) * dpr))));
  } else if (f.pointSizeF() > 0.0) {
    f.setPointSizeF(f.pointSizeF() * dpr);
  }
  if (f.letterSpacingType() == QFont::AbsoluteSpacing && f.letterSpacing() != 0.0) {
    f.setLetterSpacing(QFont::AbsoluteSpacing, f.letterSpacing() * dpr);
  }
  return f;
}

TextItem::TextItem(QQuickItem* parent)
    : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
}

void TextItem::setText(const QString& text) {
  if (m_text == text) return;
  m_text = text;
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::setFont(const QFont& font) {
  if (m_font == font) return;
  m_font = font;
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::setColor(const QColor& color) {
  if (m_color == color) return;
  m_color = color;
  m_geomDirty = true;
  update();
}

void TextItem::setHAlign(Qt::Alignment align) {
  if (m_hAlign == align) return;
  m_hAlign = align;
  m_geomDirty = true;
  update();
}

void TextItem::setVAlign(Qt::Alignment align) {
  if (m_vAlign == align) return;
  m_vAlign = align;
  m_geomDirty = true;
  update();
}

void TextItem::setElideMode(Qt::TextElideMode mode) {
  if (m_elide == mode) return;
  m_elide = mode;
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::setMaximumLineCount(int count) {
  const int clamped = std::max(0, count);
  if (m_maxLines == clamped) return;
  m_maxLines = clamped;
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::setWrapMode(QTextOption::WrapMode mode) {
  if (m_wrap == mode) return;
  m_wrap = mode;
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::setHighlightRange(int start, int end, const QColor& color) {
  if (start >= end || !color.isValid()) {
    clearHighlightRange();
    return;
  }
  if (m_hlStart == start && m_hlEnd == end && m_hlColor == color) return;
  m_hlStart = start;
  m_hlEnd = end;
  m_hlColor = color;
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::clearHighlightRange() {
  if (m_hlStart < 0 && m_hlEnd < 0) return;
  m_hlStart = -1;
  m_hlEnd = -1;
  m_hlColor = QColor();
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::resetWidth() {
  QQuickItem::resetWidth();
  m_layoutDirty = true;
  m_geomDirty = true;
  rebuildLayout();
  update();
}

void TextItem::populateSegments(const QTextLine& line, ShapedLine& sl) const {
  const int lineStart = line.textStart();
  const int lineLen = line.textLength();
  if (m_hlStart >= 0 && m_hlEnd > m_hlStart && m_hlColor.isValid()) {
    const int hs = std::clamp(m_hlStart, lineStart, lineStart + lineLen);
    const int he = std::clamp(m_hlEnd, lineStart, lineStart + lineLen);
    if (hs > lineStart) {
      sl.segments.push_back(ColoredRuns{line.glyphRuns(lineStart, hs - lineStart), false});
    }
    if (he > hs) {
      sl.segments.push_back(ColoredRuns{line.glyphRuns(hs, he - hs), true});
    }
    if (lineStart + lineLen > he) {
      sl.segments.push_back(ColoredRuns{line.glyphRuns(he, (lineStart + lineLen) - he), false});
    }
    return;
  }
  sl.segments.push_back(ColoredRuns{line.glyphRuns(), false});
}

bool TextItem::shapeSingleLine(const QString& text, const QFont& physFont, qreal tabStopPhys, qreal yPhys,
                               bool applyHighlight, ShapedLine& out) const {
  QTextLayout tl(text, physFont);
  QTextOption opt;
  opt.setWrapMode(QTextOption::NoWrap);
  opt.setTabStopDistance(tabStopPhys);
  tl.setTextOption(opt);
  tl.beginLayout();
  QTextLine line = tl.createLine();
  if (line.isValid()) {
    line.setPosition(QPointF(0.0, yPhys));
  }
  tl.endLayout();
  if (tl.lineCount() <= 0) return false;

  const QTextLine finalized = tl.lineAt(0);
  if (applyHighlight) {
    populateSegments(finalized, out);
  } else {
    out.segments.push_back(ColoredRuns{finalized.glyphRuns(), false});
  }
  out.y = yPhys;
  out.width = finalized.naturalTextWidth();
  out.height = finalized.height();
  return true;
}

void TextItem::rebuildLayout(bool onGuiThread) {
  m_layoutDirty = false;
  m_lines.clear();
  m_contentHPhys = 0.0;

  auto applyImplicit = [this, onGuiThread](qreal iw, qreal ih) {
    if (onGuiThread) {
      setImplicitWidth(iw);
      setImplicitHeight(ih);
    } else {
      QMetaObject::invokeMethod(
          this,
          [safe = QPointer<TextItem>(this), iw, ih]() {
            if (safe) {
              safe->setImplicitWidth(iw);
              safe->setImplicitHeight(ih);
            }
          },
          Qt::QueuedConnection);
    }
  };

  const qreal dpr = effectiveTextDpr(this);
  m_layoutDpr = dpr;
  const qreal invDpr = 1.0 / dpr;
  const QFont physFont = makePhysicalFont(m_font, dpr);
  const QFontMetricsF fm(physFont);

  if (m_text.isEmpty()) {
    applyImplicit(0.0, std::ceil(fm.height() * invDpr));
    return;
  }

  const qreal tabStopPhys = std::max<qreal>(16.0 * dpr, fm.horizontalAdvance(QLatin1Char(' ')) * 4.0);
  const bool hasWidth = widthValid() && width() > 0.0;
  const qreal availWPhys = hasWidth ? (width() * dpr) : 0.0;
  const bool hasNewline = m_text.contains(QLatin1Char('\n')) || m_text.contains(QLatin1Char('\r'));
  const bool singleLine = ((m_wrap == QTextOption::NoWrap) && !hasNewline) || (m_maxLines == 1);

  if (singleLine) {
    QString display = m_text;
    if (hasNewline) {
      display.replace(QLatin1Char('\r'), QLatin1Char(' '));
      display.replace(QLatin1Char('\n'), QLatin1Char(' '));
    }
    const qreal naturalWPhys = fm.horizontalAdvance(display);
    if (hasWidth && m_elide != Qt::ElideNone && naturalWPhys > availWPhys + 0.5) {
      display = fm.elidedText(display, m_elide, availWPhys);
    }

    ShapedLine sl;
    if (shapeSingleLine(display, physFont, tabStopPhys, 0.0, true, sl)) {
      m_contentHPhys = sl.height;
      m_lines.push_back(std::move(sl));
    }

    const qreal impWPhys = std::max(naturalWPhys, m_lines.empty() ? 0.0 : m_lines[0].width);
    applyImplicit(std::ceil(impWPhys * invDpr),
                  std::ceil((m_contentHPhys > 0.0 ? m_contentHPhys : fm.height()) * invDpr));
    return;
  }

  const QString prepared = prepareLayoutString(m_text);
  const qreal wrapWPhys = (m_wrap != QTextOption::NoWrap && availWPhys > 0.0) ? availWPhys : 1e6;
  QTextLayout tl(prepared, physFont);
  QTextOption opt;
  opt.setWrapMode(m_wrap != QTextOption::NoWrap ? m_wrap : QTextOption::ManualWrap);
  opt.setTabStopDistance(tabStopPhys);
  tl.setTextOption(opt);

  qreal yPhys = 0.0;
  qreal maxLineWPhys = 0.0;
  int lineCount = 0;
  int elidedTailStart = -1;
  qreal elidedTailYPhys = 0.0;

  tl.beginLayout();
  while (true) {
    QTextLine line = tl.createLine();
    if (!line.isValid()) break;
    line.setLineWidth(wrapWPhys);
    line.setPosition(QPointF(0.0, yPhys));

    const bool isLastAllowed = (m_maxLines > 0 && lineCount + 1 >= m_maxLines);
    const bool hasMoreText = (line.textStart() + line.textLength() < prepared.size());

    if (isLastAllowed && hasMoreText && m_elide != Qt::ElideNone && availWPhys > 0.0) {
      elidedTailStart = line.textStart();
      elidedTailYPhys = yPhys;
      break;
    }

    yPhys += line.height();
    ++lineCount;
    if (isLastAllowed) break;
  }
  tl.endLayout();

  const int finalizedCount = (elidedTailStart >= 0) ? lineCount : std::min(lineCount, tl.lineCount());
  yPhys = 0.0;
  for (int li = 0; li < finalizedCount; ++li) {
    const QTextLine line = tl.lineAt(li);
    ShapedLine sl;
    populateSegments(line, sl);
    sl.y = line.y();
    sl.width = line.naturalTextWidth();
    sl.height = line.height();
    maxLineWPhys = std::max(maxLineWPhys, sl.width);
    yPhys = line.y() + line.height();
    m_lines.push_back(std::move(sl));
  }

  if (elidedTailStart >= 0) {
    QString tail = prepared.mid(elidedTailStart);
    tail.replace(QChar::LineSeparator, QLatin1Char(' '));
    const QString elidedTail = fm.elidedText(tail, m_elide, availWPhys);
    ShapedLine sl;
    if (shapeSingleLine(elidedTail, physFont, tabStopPhys, elidedTailYPhys, false, sl)) {
      maxLineWPhys = std::max(maxLineWPhys, sl.width);
      yPhys = elidedTailYPhys + sl.height;
      m_lines.push_back(std::move(sl));
    }
  }

  m_contentHPhys = yPhys;
  applyImplicit(std::ceil(maxLineWPhys * invDpr),
                std::ceil((m_contentHPhys > 0.0 ? m_contentHPhys : fm.height()) * invDpr));
}

void TextItem::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (!qFuzzyCompare(newGeo.width(), oldGeo.width())) {
    m_layoutDirty = true;
    m_geomDirty = true;
    rebuildLayout();
    update();
  } else if (!qFuzzyCompare(newGeo.height(), oldGeo.height())) {
    m_geomDirty = true;
    update();
  }
}

void TextItem::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
    const qreal dpr = effectiveTextDpr(this);
    if (!qFuzzyCompare(m_layoutDpr, dpr) || !qFuzzyCompare(m_lastDpr, dpr)) {
      m_lastDpr = dpr;
      m_layoutDirty = true;
      m_geomDirty = true;
      rebuildLayout();
      update();
    }
  }
}

QSGNode* TextItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  if (m_text.isEmpty() || m_color.alpha() == 0 || !window()) {
    delete oldNode;
    return nullptr;
  }

  GlyphAtlasCache* atlas = atlasForWindow(window());
  if (!atlas) {
    delete oldNode;
    return nullptr;
  }

  const qreal dpr = effectiveTextDpr(this);
  const qreal rawDpr = window()->effectiveDevicePixelRatio();
  const bool useLcd = (rawDpr >= 0.98 && rawDpr <= 1.05) &&
                      (window()->color().alpha() == 255) &&
                      !hasLayeredAncestor(this) &&
                      envAllowsLcd() &&
                      runtime::rhiSupportsDualSourceBlending(window()->rhi());

  auto* node = static_cast<TextAtlasSGNode*>(oldNode);
  if (!node || node->atlas() != atlas || node->useDualSource() != useLcd) {
    delete oldNode;
    node = new TextAtlasSGNode(atlas, useLcd);
    atlas->registerClient(this);
    m_geomDirty = true;
  }

  const QPointF sceneOrigin = mapToScene(QPointF(0.0, 0.0));
  const qreal physOriginX = sceneOrigin.x() * dpr;
  const qreal physOriginY = sceneOrigin.y() * dpr;
  const qreal fracX = physOriginX - std::floor(physOriginX);
  const qreal fracY = physOriginY - std::floor(physOriginY);

  if (!qFuzzyCompare(m_layoutDpr, dpr)) {
    m_layoutDirty = true;
    m_geomDirty = true;
  }
  if (!qFuzzyCompare(m_lastDpr, dpr) || m_lastAtlasGen != atlas->generation() ||
      std::abs(fracX - m_lastSceneFracX) > 1e-3 || std::abs(fracY - m_lastSceneFracY) > 1e-3) {
    m_lastDpr = dpr;
    m_lastSceneFracX = fracX;
    m_lastSceneFracY = fracY;
    m_geomDirty = true;
  }

  if (m_layoutDirty) rebuildLayout(false);
  if (!m_geomDirty) return node;
  m_geomDirty = false;

  const qreal boxWPhys = (width() > 0.0 ? width() : implicitWidth()) * dpr;
  const qreal boxHPhys = (height() > 0.0 ? height() : implicitHeight()) * dpr;

  qreal yOffsetPhys = 0.0;
  if (m_vAlign == Qt::AlignVCenter) {
    yOffsetPhys = (boxHPhys - m_contentHPhys) * 0.5;
  } else if (m_vAlign == Qt::AlignBottom) {
    yOffsetPhys = boxHPhys - m_contentHPhys;
  }

  const PremulRgba normal = toPremul(m_color);
  const PremulRgba hl = m_hlColor.isValid() ? toPremul(m_hlColor) : normal;

  const qreal invDpr = 1.0 / dpr;
  const int opsz10 = extractOpsz10(m_font);

  std::vector<TextAtlasVertex> verts;
  for (int attempt = 0; attempt < 2; ++attempt) {
    const std::uint64_t genStart = atlas->generation();
    verts.clear();
    verts.reserve(static_cast<std::size_t>(m_text.size()) * 4);

    bool atlasReset = false;
    for (const ShapedLine& sl : m_lines) {
      qreal xOffsetPhys = 0.0;
      if (m_hAlign == Qt::AlignHCenter) {
        xOffsetPhys = (boxWPhys - sl.width) * 0.5;
      } else if (m_hAlign == Qt::AlignRight) {
        xOffsetPhys = boxWPhys - sl.width;
      }
      const qreal lineOriginPhysX = std::round(physOriginX + xOffsetPhys);

      for (const ColoredRuns& seg : sl.segments) {
        const PremulRgba& col = seg.highlighted ? hl : normal;
        const QColor& fgColor = (seg.highlighted && m_hlColor.isValid()) ? m_hlColor : m_color;

        for (const QGlyphRun& run : seg.runs) {
          const QRawFont rf = run.rawFont();
          const bool runIsColor = runtime::isColorGlyph(rf);
          const auto gids = run.glyphIndexes();
          const auto positions = run.positions();
          const qsizetype count = std::min(gids.size(), positions.size());
          for (qsizetype i = 0; i < count; ++i) {
            const qreal fx = lineOriginPhysX + positions[i].x();
            int ix = 0;
            int subBin = 0;
            if (runIsColor) {
              ix = static_cast<int>(std::lround(fx));
            } else {
              ix = static_cast<int>(std::floor(fx));
              subBin = static_cast<int>(std::floor((fx - static_cast<qreal>(ix)) * 4.0 + 0.5));
              if (subBin >= 4) {
                subBin = 0;
                ++ix;
              }
            }
            const AtlasGlyph& ag = atlas->resolve(rf, gids[i], subBin, opsz10, fgColor, useLcd);
            if (atlas->generation() != genStart) {
              atlasReset = true;
              break;
            }
            if (!ag.valid) continue;

            // positions[i] are shaped in physical pixels; subpixel bin handles fractional X.
            // Snap line baseline once and add integer glyph bearing so stems never wobble.
            const qreal gx = (static_cast<qreal>(ix) + static_cast<qreal>(ag.bearingX) - physOriginX) * invDpr;
            const qreal gy = (std::round(physOriginY + yOffsetPhys + positions[i].y()) + static_cast<qreal>(ag.bearingY) - physOriginY) * invDpr;
            const qreal gw = static_cast<qreal>(ag.width) * invDpr;
            const qreal gh = static_cast<qreal>(ag.height) * invDpr;

            const float x0 = static_cast<float>(gx);
            const float y0 = static_cast<float>(gy);
            const float x1 = static_cast<float>(gx + gw);
            const float y1 = static_cast<float>(gy + gh);
            const float mode = ag.isLcd ? 2.0f : (ag.isColor ? 1.0f : 0.0f);

            verts.push_back(TextAtlasVertex{x0, y0, ag.u0, ag.v0, col.r, col.g, col.b, col.a, mode});
            verts.push_back(TextAtlasVertex{x1, y0, ag.u1, ag.v0, col.r, col.g, col.b, col.a, mode});
            verts.push_back(TextAtlasVertex{x1, y1, ag.u1, ag.v1, col.r, col.g, col.b, col.a, mode});
            verts.push_back(TextAtlasVertex{x0, y1, ag.u0, ag.v1, col.r, col.g, col.b, col.a, mode});
          }
          if (atlasReset) break;
        }
        if (atlasReset) break;
      }
      if (atlasReset) break;
    }
    if (!atlasReset) break;
  }

  m_lastAtlasGen = atlas->generation();
  node->setQuads(verts);
  return node;
}

} // namespace lerp::kit::detail
