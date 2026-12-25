#include "TextAtlas.hpp"
#include "PrivateHelpers.hpp"

#include <QFontMetricsF>
#include <QImage>
#include <QPointer>
#include <QQuickWindow>
#include <QRawFont>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGMaterialShader>
#include <QSGTexture>
#include <QTextLayout>

#include <algorithm>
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
  bool valid = false;
};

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
  explicit GlyphAtlasCache(QQuickWindow* win)
      : m_window(win)
      , m_atlasSize(kInitialAtlasSize)
      , m_image(kInitialAtlasSize, kInitialAtlasSize, QImage::Format_RGBA8888_Premultiplied) {
    m_image.fill(Qt::transparent);
    m_shelfX = 4;
    m_shelfY = 1;
    m_shelfH = 4;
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

  const AtlasGlyph& resolve(const QRawFont& rf, quint32 glyphId, qreal dpr, int opsz10) {
    const qreal physSize = std::max<qreal>(1.0, rf.pixelSize() * dpr);
    GlyphKey key{
        rf.familyName().toStdString(),
        rf.styleName().toStdString(),
        static_cast<int>(std::lround(physSize * 100.0)),
        rf.weight(),
        rf.style() != QFont::StyleNormal ? 1 : 0,
        opsz10,
        glyphId,
    };

    if (auto it = m_glyphs.find(key); it != m_glyphs.end()) {
      return it->second;
    }

    QRawFont scaled = rf;
    scaled.setPixelSize(physSize);
    const QRectF sbr = scaled.boundingRect(glyphId);
    QImage bmp = scaled.alphaMapForGlyph(glyphId, QRawFont::PixelAntialiasing);

    AtlasGlyph entry{};
    if (bmp.isNull() || bmp.width() <= 0 || bmp.height() <= 0) {
      return m_glyphs.emplace(std::move(key), entry).first->second;
    }

    const int gw = bmp.width();
    const int gh = bmp.height();
    const int pad = 1;

    if (gw + pad * 2 > kMaxAtlasSize || gh + pad * 2 > kMaxAtlasSize) {
      return m_glyphs.emplace(std::move(key), entry).first->second;
    }

    // Shelf allocation
    if (m_shelfX + gw + pad > m_atlasSize) {
      m_shelfX = 1;
      m_shelfY += m_shelfH + pad;
      m_shelfH = 0;
    }
    if (m_shelfY + gh + pad > m_atlasSize) {
      if (m_atlasSize < kMaxAtlasSize) {
        // Grow atlas 1024 -> 2048 on demand (4x capacity for font pickers / large CJK sets).
        m_atlasSize = kMaxAtlasSize;
      }
      m_glyphs.clear();
      m_image = QImage(m_atlasSize, m_atlasSize, QImage::Format_RGBA8888_Premultiplied);
      m_image.fill(Qt::transparent);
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

    const bool isAlphaOnly = (bmp.format() == QImage::Format_Alpha8 ||
                              bmp.format() == QImage::Format_Grayscale8);
    if (isAlphaOnly) {
      const QImage a8 = (bmp.format() == QImage::Format_Alpha8)
                            ? bmp
                            : bmp.convertToFormat(QImage::Format_Alpha8);
      for (int y = 0; y < gh; ++y) {
        const uchar* src = a8.constScanLine(y);
        uchar* dst = m_image.scanLine(dstY + y) + dstX * 4;
        for (int x = 0; x < gw; ++x) {
          const uchar a = src[x];
          dst[x * 4 + 0] = a;
          dst[x * 4 + 1] = a;
          dst[x * 4 + 2] = a;
          dst[x * 4 + 3] = a;
        }
      }
      entry.isColor = false;
    } else if (bmp.format() == QImage::Format_Indexed8) {
      const auto table = bmp.colorTable();
      for (int y = 0; y < gh; ++y) {
        const uchar* src = bmp.constScanLine(y);
        uchar* dst = m_image.scanLine(dstY + y) + dstX * 4;
        for (int x = 0; x < gw; ++x) {
          const uchar a = table.empty() ? src[x] : static_cast<uchar>(qGray(table[src[x]]));
          dst[x * 4 + 0] = a;
          dst[x * 4 + 1] = a;
          dst[x * 4 + 2] = a;
          dst[x * 4 + 3] = a;
        }
      }
      entry.isColor = false;
    } else {
      const QImage rgba = bmp.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
      for (int y = 0; y < gh; ++y) {
        std::memcpy(m_image.scanLine(dstY + y) + dstX * 4, rgba.constScanLine(y), static_cast<std::size_t>(gw) * 4);
      }
      entry.isColor = true;
    }

    const float invSize = 1.0f / static_cast<float>(m_atlasSize);
    entry.u0 = static_cast<float>(dstX) * invSize;
    entry.v0 = static_cast<float>(dstY) * invSize;
    entry.u1 = static_cast<float>(dstX + gw) * invSize;
    entry.v1 = static_cast<float>(dstY + gh) * invSize;
    entry.bearingX = static_cast<float>(sbr.x());
    entry.bearingY = static_cast<float>(sbr.y());
    entry.width = gw;
    entry.height = gh;
    entry.valid = true;

    m_dirty = true;
    return m_glyphs.emplace(std::move(key), entry).first->second;
  }

  QSGTexture* ensureUploadedTexture() {
    if (!m_window) return m_texture.get();
    if (!m_texture || m_dirty) {
      m_dirty = false;
      std::unique_ptr<QSGTexture> fresh(m_window->createTextureFromImage(
          m_image, QQuickWindow::TextureHasAlphaChannel));
      if (fresh) {
        // 1:1 physical-pixel rasterized glyphs must use Nearest filtering (matching Qt
        // NativeRendering) so fractional HiDPI (1.25x/1.5x) never bilinear-blurs glyph stems.
        fresh->setFiltering(QSGTexture::Nearest);
        fresh->setMipmapFiltering(QSGTexture::None);
        fresh->setHorizontalWrapMode(QSGTexture::ClampToEdge);
        fresh->setVerticalWrapMode(QSGTexture::ClampToEdge);
        if (m_texture) {
          m_retired.push_back(std::move(m_texture));
          while (m_retired.size() > 3) {
            m_retired.erase(m_retired.begin());
          }
        }
        m_texture = std::move(fresh);
      }
    }
    return m_texture.get();
  }

private:
  void notifyClientsAtlasReset() {
    if (!m_window) return;
    // Queue updates safely on the GUI thread so every TextItem re-emits UVs for the new atlas generation.
    std::vector<QPointer<TextItem>> copy = m_clients;
    QMetaObject::invokeMethod(m_window, [copy = std::move(copy)]() {
      for (const auto& item : copy) {
        if (item) item->update();
      }
    }, Qt::QueuedConnection);
  }

  QPointer<QQuickWindow> m_window;
  int m_atlasSize = kInitialAtlasSize;
  QImage m_image;
  std::unique_ptr<QSGTexture> m_texture;
  std::vector<std::unique_ptr<QSGTexture>> m_retired;
  std::vector<QPointer<TextItem>> m_clients;
  std::unordered_map<GlyphKey, AtlasGlyph, GlyphKeyHash> m_glyphs;
  int m_shelfX = 0;
  int m_shelfY = 0;
  int m_shelfH = 0;
  std::uint64_t m_generation = 1;
  bool m_dirty = true;
};

GlyphAtlasCache* atlasForWindow(QQuickWindow* win) {
  if (!win) return nullptr;
  static std::mutex s_mu;
  static std::unordered_map<QQuickWindow*, GlyphAtlasCache*> s_caches;
  {
    std::lock_guard<std::mutex> lk(s_mu);
    if (auto it = s_caches.find(win); it != s_caches.end()) {
      return it->second;
    }
  }
  auto* cache = new GlyphAtlasCache(win);
  {
    std::lock_guard<std::mutex> lk(s_mu);
    s_caches[win] = cache;
  }
  auto releaseAtlas = [win]() {
    GlyphAtlasCache* dead = nullptr;
    {
      std::lock_guard<std::mutex> lk(s_mu);
      if (auto it = s_caches.find(win); it != s_caches.end()) {
        dead = it->second;
        s_caches.erase(it);
      }
    }
    delete dead;
  };
  QObject::connect(win, &QQuickWindow::sceneGraphInvalidated, win, releaseAtlas, Qt::DirectConnection);
  QObject::connect(win, &QObject::destroyed, win, releaseAtlas);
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

class TextAtlasShader final : public QSGMaterialShader {
public:
  TextAtlasShader() {
    setShaderFileName(VertexStage, QStringLiteral(":/lerpkit/shaders/text_atlas.vert.qsb"));
    setShaderFileName(FragmentStage, QStringLiteral(":/lerpkit/shaders/text_atlas.frag.qsb"));
  }

  bool updateUniformData(RenderState& state, QSGMaterial*, QSGMaterial*) override {
    bool changed = false;
    QByteArray* buf = state.uniformData();
    if (!buf || buf->size() < 68) return false;
    if (state.isMatrixDirty()) {
      const QMatrix4x4 m = state.combinedMatrix();
      std::memcpy(buf->data(), m.constData(), 64);
      changed = true;
    }
    if (state.isOpacityDirty()) {
      const float opacity = state.opacity();
      std::memcpy(buf->data() + 64, &opacity, 4);
      changed = true;
    }
    return changed;
  }

  void updateSampledImage(RenderState& state, int binding, QSGTexture** texture,
                          QSGMaterial* newMat, QSGMaterial*) override;
};

class TextAtlasMaterial final : public QSGMaterial {
public:
  explicit TextAtlasMaterial(GlyphAtlasCache* atlas)
      : m_atlas(atlas) {
    setFlag(Blending, true);
    setFlag(RequiresFullMatrix, false);
  }

  QSGMaterialType* type() const override {
    static QSGMaterialType s_type;
    return &s_type;
  }

  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override {
    return new TextAtlasShader();
  }

  int compare(const QSGMaterial* other) const override {
    const auto* o = static_cast<const TextAtlasMaterial*>(other);
    if (m_atlas == o->m_atlas) return 0;
    return m_atlas < o->m_atlas ? -1 : 1;
  }

  GlyphAtlasCache* atlas() const noexcept { return m_atlas; }

private:
  GlyphAtlasCache* m_atlas = nullptr;
};

void TextAtlasShader::updateSampledImage(RenderState& state, int binding, QSGTexture** texture,
                                         QSGMaterial* newMat, QSGMaterial*) {
  if (binding != 1 || !newMat) return;
  auto* mat = static_cast<TextAtlasMaterial*>(newMat);
  if (GlyphAtlasCache* atlas = mat->atlas()) {
    if (QSGTexture* tex = atlas->ensureUploadedTexture()) {
      tex->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
      *texture = tex;
    }
  }
}

class TextAtlasSGNode final : public QSGGeometryNode {
public:
  explicit TextAtlasSGNode(GlyphAtlasCache* atlas)
      : m_mat(atlas) {
    auto* geom = new QSGGeometry(textAtlasAttributes(), 0, 0, QSGGeometry::UnsignedShortType);
    geom->setDrawingMode(QSGGeometry::DrawTriangles);
    setGeometry(geom);
    setFlag(QSGNode::OwnsGeometry, true);
    setMaterial(&m_mat);
    setFlag(QSGNode::OwnsMaterial, false);
  }

  GlyphAtlasCache* atlas() const noexcept { return m_mat.atlas(); }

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

bool TextItem::shapeSingleLine(const QString& text, qreal tabStop, qreal y,
                               bool applyHighlight, ShapedLine& out) const {
  QTextLayout tl(text, m_font);
  QTextOption opt;
  opt.setWrapMode(QTextOption::NoWrap);
  opt.setTabStopDistance(tabStop);
  tl.setTextOption(opt);
  tl.beginLayout();
  QTextLine line = tl.createLine();
  if (line.isValid()) {
    line.setPosition(QPointF(0.0, y));
  }
  tl.endLayout();
  if (tl.lineCount() <= 0) return false;

  const QTextLine finalized = tl.lineAt(0);
  if (applyHighlight) {
    populateSegments(finalized, out);
  } else {
    out.segments.push_back(ColoredRuns{finalized.glyphRuns(), false});
  }
  out.y = y;
  out.width = finalized.naturalTextWidth();
  out.height = finalized.height();
  return true;
}

void TextItem::rebuildLayout() {
  m_layoutDirty = false;
  m_lines.clear();
  m_contentH = 0.0;

  const QFontMetricsF fm(m_font);
  if (m_text.isEmpty()) {
    setImplicitWidth(0.0);
    setImplicitHeight(std::ceil(fm.height()));
    return;
  }

  const qreal tabStop = std::max<qreal>(16.0, fm.horizontalAdvance(QLatin1Char(' ')) * 4.0);
  const bool hasWidth = widthValid() && width() > 0.0;
  const qreal availW = hasWidth ? width() : 0.0;
  const bool hasNewline = m_text.contains(QLatin1Char('\n')) || m_text.contains(QLatin1Char('\r'));
  const bool singleLine = ((m_wrap == QTextOption::NoWrap) && !hasNewline) || (m_maxLines == 1);

  if (singleLine) {
    QString display = m_text;
    if (hasNewline) {
      display.replace(QLatin1Char('\r'), QLatin1Char(' '));
      display.replace(QLatin1Char('\n'), QLatin1Char(' '));
    }
    const qreal naturalW = fm.horizontalAdvance(display);
    if (hasWidth && m_elide != Qt::ElideNone && naturalW > availW) {
      display = fm.elidedText(display, m_elide, availW);
    }

    ShapedLine sl;
    if (shapeSingleLine(display, tabStop, 0.0, true, sl)) {
      m_contentH = sl.height;
      m_lines.push_back(std::move(sl));
    }

    const qreal impW = std::max(naturalW, m_lines.empty() ? 0.0 : m_lines[0].width);
    setImplicitWidth(std::ceil(impW));
    setImplicitHeight(std::ceil(m_contentH > 0.0 ? m_contentH : fm.height()));
    return;
  }

  const QString prepared = prepareLayoutString(m_text);
  const qreal wrapW = (m_wrap != QTextOption::NoWrap && availW > 0.0) ? availW : 1e6;
  QTextLayout tl(prepared, m_font);
  QTextOption opt;
  opt.setWrapMode(m_wrap != QTextOption::NoWrap ? m_wrap : QTextOption::ManualWrap);
  opt.setTabStopDistance(tabStop);
  tl.setTextOption(opt);

  qreal y = 0.0;
  qreal maxLineW = 0.0;
  int lineCount = 0;
  int elidedTailStart = -1;
  qreal elidedTailY = 0.0;

  tl.beginLayout();
  while (true) {
    QTextLine line = tl.createLine();
    if (!line.isValid()) break;
    line.setLineWidth(wrapW);
    line.setPosition(QPointF(0.0, y));

    const bool isLastAllowed = (m_maxLines > 0 && lineCount + 1 >= m_maxLines);
    const bool hasMoreText = (line.textStart() + line.textLength() < prepared.size());

    if (isLastAllowed && hasMoreText && m_elide != Qt::ElideNone && availW > 0.0) {
      elidedTailStart = line.textStart();
      elidedTailY = y;
      break;
    }

    y += line.height();
    ++lineCount;
    if (isLastAllowed) break;
  }
  tl.endLayout();

  const int finalizedCount = (elidedTailStart >= 0) ? lineCount : std::min(lineCount, tl.lineCount());
  y = 0.0;
  for (int li = 0; li < finalizedCount; ++li) {
    const QTextLine line = tl.lineAt(li);
    ShapedLine sl;
    populateSegments(line, sl);
    sl.y = line.y();
    sl.width = line.naturalTextWidth();
    sl.height = line.height();
    maxLineW = std::max(maxLineW, sl.width);
    y = line.y() + line.height();
    m_lines.push_back(std::move(sl));
  }

  if (elidedTailStart >= 0) {
    QString tail = prepared.mid(elidedTailStart);
    tail.replace(QChar::LineSeparator, QLatin1Char(' '));
    const QString elidedTail = fm.elidedText(tail, m_elide, availW);
    ShapedLine sl;
    if (shapeSingleLine(elidedTail, tabStop, elidedTailY, false, sl)) {
      maxLineW = std::max(maxLineW, sl.width);
      y = elidedTailY + sl.height;
      m_lines.push_back(std::move(sl));
    }
  }

  m_contentH = y;
  setImplicitWidth(std::ceil(maxLineW));
  setImplicitHeight(std::ceil(m_contentH > 0.0 ? m_contentH : fm.height()));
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
    const qreal dpr = std::max<qreal>(1.0, itemDpr(this));
    if (!qFuzzyCompare(m_lastDpr, dpr)) {
      m_lastDpr = dpr;
      m_geomDirty = true;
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

  auto* node = static_cast<TextAtlasSGNode*>(oldNode);
  if (!node || node->atlas() != atlas) {
    delete oldNode;
    node = new TextAtlasSGNode(atlas);
    atlas->registerClient(this);
    m_geomDirty = true;
  }

  const qreal dpr = std::max({1.0, window()->effectiveDevicePixelRatio(), window()->devicePixelRatio()});
  const QPointF sceneOrigin = mapToScene(QPointF(0.0, 0.0));
  const qreal physOriginX = sceneOrigin.x() * dpr;
  const qreal physOriginY = sceneOrigin.y() * dpr;
  const qreal fracX = physOriginX - std::floor(physOriginX);
  const qreal fracY = physOriginY - std::floor(physOriginY);

  if (!qFuzzyCompare(m_lastDpr, dpr) || m_lastAtlasGen != atlas->generation() ||
      std::abs(fracX - m_lastSceneFracX) > 1e-3 || std::abs(fracY - m_lastSceneFracY) > 1e-3) {
    m_lastDpr = dpr;
    m_lastSceneFracX = fracX;
    m_lastSceneFracY = fracY;
    m_geomDirty = true;
  }

  if (m_layoutDirty) rebuildLayout();
  if (!m_geomDirty) return node;
  m_geomDirty = false;

  const qreal boxW = width() > 0.0 ? width() : implicitWidth();
  const qreal boxH = height() > 0.0 ? height() : implicitHeight();

  qreal yOffset = 0.0;
  if (m_vAlign == Qt::AlignVCenter) {
    yOffset = (boxH - m_contentH) * 0.5;
  } else if (m_vAlign == Qt::AlignBottom) {
    yOffset = boxH - m_contentH;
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
      qreal xOffset = 0.0;
      if (m_hAlign == Qt::AlignHCenter) {
        xOffset = (boxW - sl.width) * 0.5;
      } else if (m_hAlign == Qt::AlignRight) {
        xOffset = boxW - sl.width;
      }

      for (const ColoredRuns& seg : sl.segments) {
        const PremulRgba& col = seg.highlighted ? hl : normal;

        for (const QGlyphRun& run : seg.runs) {
          const QRawFont rf = run.rawFont();
          const auto gids = run.glyphIndexes();
          const auto positions = run.positions();
          const qsizetype count = std::min(gids.size(), positions.size());
          for (qsizetype i = 0; i < count; ++i) {
            const AtlasGlyph& ag = atlas->resolve(rf, gids[i], dpr, opsz10);
            if (atlas->generation() != genStart) {
              atlasReset = true;
              break;
            }
            if (!ag.valid) continue;

            // Snap in scene physical-pixel space so every glyph lands on exact integer
            // physical pixels even when ancestors sit at fractional logical coords on 1.5x DPR.
            const qreal gx = (std::round(physOriginX + (xOffset + positions[i].x()) * dpr + static_cast<qreal>(ag.bearingX)) - physOriginX) * invDpr;
            const qreal gy = (std::round(physOriginY + (yOffset + positions[i].y()) * dpr + static_cast<qreal>(ag.bearingY)) - physOriginY) * invDpr;
            const qreal gw = static_cast<qreal>(ag.width) * invDpr;
            const qreal gh = static_cast<qreal>(ag.height) * invDpr;

            const float x0 = static_cast<float>(gx);
            const float y0 = static_cast<float>(gy);
            const float x1 = static_cast<float>(gx + gw);
            const float y1 = static_cast<float>(gy + gh);
            const float mode = ag.isColor ? 1.0f : 0.0f;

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
