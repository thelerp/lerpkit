// Unit test suite for LerpKit low-level primitives (SubpixelGlyph, TextItem,
// PointerArea, SmoothScrollArea, TextInputItem, ContinuousRect).
#include "ContinuousRect.hpp"
#include "PublicPrimitives.hpp"
#include "SubpixelGlyph.hpp"
#include "TextAtlas.hpp"
#include "lerp/kit/LerpKit.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QFocusEvent>
#include <QFont>
#include <QFontMetricsF>
#include <QGlyphRun>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QList>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QQuickWindow>
#include <QRawFont>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QTextLayout>
#include <QTextOption>
#include <QVariant>
#include <QWheelEvent>

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

using namespace lerp::kit;

namespace {

double alphaCenterOfMassX(const runtime::SubpixelGlyphBitmap& bmp) {
  const QImage img = (bmp.image.format() == QImage::Format_Alpha8 ||
                      bmp.image.format() == QImage::Format_Grayscale8)
                         ? bmp.image
                         : bmp.image.convertToFormat(QImage::Format_Alpha8);
  double sumX = 0.0;
  double sumA = 0.0;
  for (int y = 0; y < img.height(); ++y) {
    const uchar* row = img.constScanLine(y);
    for (int x = 0; x < img.width(); ++x) {
      const double a = static_cast<double>(row[x]);
      sumX += static_cast<double>(x) * a;
      sumA += a;
    }
  }
  assert(sumA > 0.0);
  return static_cast<double>(bmp.bearingX) + (sumX / sumA);
}

// ---------------------------------------------------------------------------
// 1. Text Rendering & Subpixel Positioning (SubpixelGlyph + TextItem)
// ---------------------------------------------------------------------------

void testSubpixelBinsMonotonic() {
  QFont f(QStringLiteral("Geist"));
  f.setStyleHint(QFont::SansSerif);
  f.setPixelSize(20);
  f.setHintingPreference(QFont::PreferVerticalHinting);

  QTextLayout tl(QStringLiteral("Noto Serif"), f);
  tl.beginLayout();
  QTextLine line = tl.createLine();
  assert(line.isValid());
  tl.endLayout();

  const QList<QGlyphRun> runs = line.glyphRuns();
  assert(!runs.isEmpty());

  int testedGlyphs = 0;
  int wideGlyphsTested = 0;
  int subpixelActiveGlyphs = 0;
  std::array<double, 3> stepSums{0.0, 0.0, 0.0};

  for (const QGlyphRun& run : runs) {
    const QRawFont rf = run.rawFont();
    assert(rf.isValid());
    const QList<quint32> gids = run.glyphIndexes();
    for (const quint32 gid : gids) {
      std::array<runtime::SubpixelGlyphBitmap, 4> bmps{};
      bool allValid = true;
      for (int bin = 0; bin < 4; ++bin) {
        bmps[static_cast<std::size_t>(bin)] =
            runtime::rasterizeSubpixelGlyph(rf, gid, static_cast<qreal>(bin) * 0.25);
        if (!bmps[static_cast<std::size_t>(bin)].valid ||
            bmps[static_cast<std::size_t>(bin)].isColor) {
          allValid = false;
          break;
        }
      }
      if (!allValid) continue; // Skip whitespace / empty glyphs

      std::array<double, 4> com{};
      for (int bin = 0; bin < 4; ++bin) {
        com[static_cast<std::size_t>(bin)] =
            alphaCenterOfMassX(bmps[static_cast<std::size_t>(bin)]);
        assert(std::isfinite(com[static_cast<std::size_t>(bin)]));
      }

      ++testedGlyphs;
      // When the platform font engine supports subpixel positioning, each 0.25 px
      // bin shift must advance the rasterized alpha center-of-mass monotonically
      // by +0.25 +/- 0.08 px.
      if (std::abs(com[3] - com[0]) > 1e-3) {
        ++subpixelActiveGlyphs;
        const bool isWideGlyph = (bmps[0].image.width() >= 6);
        if (isWideGlyph) ++wideGlyphsTested;
        for (int bin = 1; bin < 4; ++bin) {
          const double step = com[static_cast<std::size_t>(bin)] -
                              com[static_cast<std::size_t>(bin - 1)];
          stepSums[static_cast<std::size_t>(bin - 1)] += step;
          assert(step > 0.10);
          if (isWideGlyph) {
            assert(std::abs(step - 0.25) <= 0.08);
          }
        }
        assert(std::abs((com[3] - com[0]) - 0.75) <= 0.08);
      }
    }
  }

  assert(testedGlyphs >= 5);
  if (subpixelActiveGlyphs > 0) {
    assert(wideGlyphsTested >= 5);
    for (int i = 0; i < 3; ++i) {
      const double meanStep = stepSums[static_cast<std::size_t>(i)] /
                              static_cast<double>(subpixelActiveGlyphs);
      assert(std::abs(meanStep - 0.25) <= 0.05);
    }
  }
}

void testLcdSubpixelGlyphMask() {
  QFont f(QStringLiteral("Geist"));
  f.setStyleHint(QFont::SansSerif);
  f.setPixelSize(20);
  f.setHintingPreference(QFont::PreferVerticalHinting);

  QTextLayout tl(QStringLiteral("AHOe"), f);
  tl.beginLayout();
  QTextLine line = tl.createLine();
  assert(line.isValid());
  tl.endLayout();

  const QList<QGlyphRun> runs = line.glyphRuns();
  assert(!runs.isEmpty());

  int testedGlyphs = 0;
  int distinctRgbPixels = 0;
  for (const QGlyphRun& run : runs) {
    const QRawFont rf = run.rawFont();
    assert(rf.isValid());
    for (const quint32 gid : run.glyphIndexes()) {
      const runtime::SubpixelGlyphBitmap bmp =
          runtime::rasterizeSubpixelGlyph(rf, gid, 0.25, QColor(), /*allowLcd=*/true);
      assert(bmp.valid);
      assert(bmp.isLcd);
      assert(!bmp.isColor);
      assert(bmp.image.format() == QImage::Format_RGB32);
      assert(bmp.image.width() > 0 && bmp.image.height() > 0);
      ++testedGlyphs;

      for (int y = 0; y < bmp.image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(bmp.image.constScanLine(y));
        for (int x = 0; x < bmp.image.width(); ++x) {
          const int r = qRed(row[x]);
          const int g = qGreen(row[x]);
          const int b = qBlue(row[x]);
          if (r != g || g != b) {
            ++distinctRgbPixels;
          }
        }
      }
    }
  }

  assert(testedGlyphs >= 4);
  assert(distinctRgbPixels > 0);
}

void testPhysicalFontScaling() {
  QFont f(QStringLiteral("Geist"));
  f.setPixelSize(14);
  f.setWeight(QFont::DemiBold);
  f.setItalic(true);
  f.setHintingPreference(QFont::PreferVerticalHinting);
  f.setLetterSpacing(QFont::AbsoluteSpacing, 2.0);

  const QFont phys = detail::makePhysicalFont(f, 1.5);
  assert(phys.pixelSize() == 21);
  assert(phys.letterSpacingType() == QFont::AbsoluteSpacing);
  assert(std::abs(phys.letterSpacing() - 3.0) < 1e-6);
  assert(phys.family() == f.family());
  assert(phys.weight() == f.weight());
  assert(phys.italic() == f.italic());
  assert(phys.hintingPreference() == f.hintingPreference());

  // 1.0x DPR returns unchanged metrics
  const QFont same = detail::makePhysicalFont(f, 1.0);
  assert(same.pixelSize() == 14);
  assert(std::abs(same.letterSpacing() - 2.0) < 1e-6);

  // Percentage letter spacing must not be multiplied by DPR
  QFont pctFont(QStringLiteral("Geist"));
  pctFont.setPointSizeF(10.0);
  pctFont.setLetterSpacing(QFont::PercentageSpacing, 105.0);
  const QFont pctPhys = detail::makePhysicalFont(pctFont, 1.5);
  assert(std::abs(pctPhys.pointSizeF() - 15.0) < 1e-6);
  assert(pctPhys.letterSpacingType() == QFont::PercentageSpacing);
  assert(std::abs(pctPhys.letterSpacing() - 105.0) < 1e-6);
}

void testTextItemLayoutAndWrapping() {
  QFont f(QStringLiteral("Geist"));
  f.setStyleHint(QFont::SansSerif);
  f.setPixelSize(14);

  detail::TextItem item;
  item.setFont(f);

  // Empty string
  item.setText(QString());
  assert(std::abs(item.implicitWidth()) < 1e-6);
  assert(item.implicitHeight() > 0.0);
  const qreal singleLineH = item.implicitHeight();

  // Single-line implicit width scales with text length
  item.setText(QStringLiteral("Hi"));
  const qreal shortW = item.implicitWidth();
  assert(shortW > 0.0);

  item.setText(QStringLiteral("Hello LerpKit Typography Engine"));
  const qreal longW = item.implicitWidth();
  assert(longW > shortW + 40.0);
  assert(std::abs(item.implicitHeight() - singleLineH) <= 4.0);

  // ElideRight clamping: explicit width stays clamped and single-line height preserved
  item.setElideMode(Qt::ElideRight);
  item.setWidth(60.0);
  assert(std::abs(item.width() - 60.0) < 1e-6);
  assert(item.implicitHeight() <= singleLineH + 4.0);

  // Highlight range on active single-line text
  item.setHighlightRange(0, 5, QColor(Qt::yellow));
  assert(item.implicitWidth() > 0.0);
  assert(item.implicitHeight() > 0.0);
  item.setHighlightRange(5, 2, QColor(Qt::yellow)); // invalid range clears cleanly
  item.clearHighlightRange();

  // Multi-line WordWrap height growth
  detail::TextItem wrapped;
  wrapped.setFont(f);
  wrapped.setWrapMode(QTextOption::WordWrap);
  wrapped.setText(QStringLiteral(
      "The quick brown fox jumps over the lazy dog repeatedly across several wrapped lines"));
  wrapped.setWidth(120.0);
  const qreal wrappedH = wrapped.implicitHeight();
  assert(wrappedH > singleLineH * 2.5);
  assert(wrapped.implicitWidth() <= 122.0);

  // maximumLineCount caps height + ElideRight clamps tail width
  wrapped.setElideMode(Qt::ElideRight);
  wrapped.setMaximumLineCount(2);
  const qreal cappedH = wrapped.implicitHeight();
  assert(cappedH > singleLineH * 1.3);
  assert(cappedH < wrappedH);
  assert(wrapped.implicitWidth() <= 122.0);

  // Resetting text to empty resets implicitWidth to 0
  wrapped.setText(QString());
  assert(std::abs(wrapped.implicitWidth()) < 1e-6);
  assert(wrapped.implicitHeight() > 0.0);
}

// ---------------------------------------------------------------------------
// 2. PointerArea Behavioral Parity
// ---------------------------------------------------------------------------

void testRapidClicksWithoutDoubleClickListener() {
  detail::PointerArea area;
  area.setSize(QSizeF(100.0, 40.0));

  int clickCount = 0;
  int releaseCount = 0;
  QObject::connect(&area, &detail::PointerArea::clicked, &area,
                   [&clickCount]() { ++clickCount; });
  QObject::connect(&area, &detail::PointerArea::released, &area,
                   [&releaseCount]() { ++releaseCount; });

  const QPointF p(20.0, 20.0);
  QMouseEvent press1(QEvent::MouseButtonPress, p, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QMouseEvent rel1(QEvent::MouseButtonRelease, p, p, p, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QMouseEvent dbl(QEvent::MouseButtonDblClick, p, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QMouseEvent rel2(QEvent::MouseButtonRelease, p, p, p, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

  QCoreApplication::sendEvent(&area, &press1);
  assert(area.isPressed());
  QCoreApplication::sendEvent(&area, &rel1);
  assert(!area.isPressed());
  assert(clickCount == 1);

  QCoreApplication::sendEvent(&area, &dbl);
  assert(area.isPressed());
  QCoreApplication::sendEvent(&area, &rel2);
  assert(!area.isPressed());
  assert(releaseCount == 2);
  assert(clickCount == 2);
}

void testDoubleClickWithListenerSuppressesSecondClick() {
  detail::PointerArea area;
  area.setSize(QSizeF(100.0, 40.0));

  int clickCount = 0;
  int dblCount = 0;
  QObject::connect(&area, &detail::PointerArea::clicked, &area,
                   [&clickCount]() { ++clickCount; });
  QObject::connect(&area, &detail::PointerArea::doubleClicked, &area,
                   [&dblCount]() { ++dblCount; });

  const QPointF p(20.0, 20.0);
  QMouseEvent press1(QEvent::MouseButtonPress, p, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QMouseEvent rel1(QEvent::MouseButtonRelease, p, p, p, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QMouseEvent dbl(QEvent::MouseButtonDblClick, p, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QMouseEvent rel2(QEvent::MouseButtonRelease, p, p, p, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

  QCoreApplication::sendEvent(&area, &press1);
  QCoreApplication::sendEvent(&area, &rel1);
  QCoreApplication::sendEvent(&area, &dbl);
  QCoreApplication::sendEvent(&area, &rel2);

  assert(dblCount == 1);
  assert(clickCount == 1);
  assert(!area.isPressed());
}

void testUnacceptedButtonIgnored() {
  detail::PointerArea area;
  area.setSize(QSizeF(100.0, 40.0));
  area.setAcceptedButtons(Qt::LeftButton);

  int signalCount = 0;
  QObject::connect(&area, &detail::PointerArea::pressed, &area, [&signalCount]() { ++signalCount; });
  QObject::connect(&area, &detail::PointerArea::released, &area, [&signalCount]() { ++signalCount; });
  QObject::connect(&area, &detail::PointerArea::clicked, &area, [&signalCount]() { ++signalCount; });
  QObject::connect(&area, &detail::PointerArea::doubleClicked, &area,
                   [&signalCount]() { ++signalCount; });

  const QPointF p(20.0, 20.0);
  QMouseEvent rPress(QEvent::MouseButtonPress, p, p, p, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
  QMouseEvent rRel(QEvent::MouseButtonRelease, p, p, p, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
  QMouseEvent rDbl(QEvent::MouseButtonDblClick, p, p, p, Qt::RightButton, Qt::RightButton, Qt::NoModifier);

  QCoreApplication::sendEvent(&area, &rPress);
  assert(!rPress.isAccepted());
  QCoreApplication::sendEvent(&area, &rRel);
  assert(!rRel.isAccepted());
  QCoreApplication::sendEvent(&area, &rDbl);
  assert(!rDbl.isAccepted());
  assert(signalCount == 0);
  assert(!area.isPressed());
}

void testDragOutAndUngrabClearHover() {
  QQuickWindow win;
  win.setGeometry(0, 0, 200, 100);

  detail::PointerArea area(win.contentItem());
  area.setPosition(QPointF(0.0, 0.0));
  area.setSize(QSizeF(100.0, 40.0));
  area.setHoverEnabled(true);

  int canceledCount = 0;
  QObject::connect(&area, &detail::PointerArea::canceled, &area,
                   [&canceledCount]() { ++canceledCount; });

  const QPointF inside(25.0, 20.0);
  const QPointF outside(150.0, 80.0);

  // Hover -> Press -> Move outside bounds clears hovered
  QHoverEvent enterEv(QEvent::HoverEnter, inside, inside, QPointF(0.0, 0.0));
  QCoreApplication::sendEvent(&area, &enterEv);
  assert(area.hovered());

  QMouseEvent pressEv(QEvent::MouseButtonPress, inside, inside, inside,
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QCoreApplication::sendEvent(&area, &pressEv);
  assert(area.isPressed());
  assert(area.hovered());

  QMouseEvent moveOutEv(QEvent::MouseMove, outside, outside, outside,
                        Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
  QCoreApplication::sendEvent(&area, &moveOutEv);
  assert(!area.hovered());
  assert(area.isPressed());

  QMouseEvent relOutEv(QEvent::MouseButtonRelease, outside, outside, outside,
                       Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QCoreApplication::sendEvent(&area, &relOutEv);
  assert(!area.isPressed());
  assert(!area.hovered());

  // Hover -> Press -> Ungrab clears hovered & pressed and emits canceled
  QHoverEvent enterEv2(QEvent::HoverEnter, inside, inside, QPointF(0.0, 0.0));
  QCoreApplication::sendEvent(&area, &enterEv2);
  assert(area.hovered());

  QMouseEvent pressEv2(QEvent::MouseButtonPress, inside, inside, inside,
                       Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QCoreApplication::sendEvent(&win, &pressEv2);
  assert(area.isPressed());
  assert(area.hovered());

  area.ungrabMouse();
  assert(!area.hovered());
  assert(!area.isPressed());
  assert(canceledCount == 1);
}

void testDestroyInReleasedNoCrash() {
  auto* area = new detail::PointerArea();
  area->setSize(QSizeF(100.0, 40.0));
  QPointer<detail::PointerArea> guard(area);

  bool releasedFired = false;
  bool clickedFired = false;
  QObject::connect(area, &detail::PointerArea::released, area, [area, &releasedFired]() {
    releasedFired = true;
    delete area;
  });
  QObject::connect(area, &detail::PointerArea::clicked, area, [&clickedFired]() {
    clickedFired = true;
  });

  const QPointF p(20.0, 20.0);
  QMouseEvent pressEv(QEvent::MouseButtonPress, p, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QMouseEvent relEv(QEvent::MouseButtonRelease, p, p, p, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

  QCoreApplication::sendEvent(area, &pressEv);
  QCoreApplication::sendEvent(area, &relEv);

  assert(releasedFired);
  assert(!clickedFired);
  assert(guard.isNull());
}

// ---------------------------------------------------------------------------
// 3. SmoothScrollArea Behavioral Parity
// ---------------------------------------------------------------------------

void testProgrammaticScrollAndShrinkClamp() {
  detail::SmoothScrollArea scroll;
  scroll.setSize(QSizeF(300.0, 200.0));
  scroll.setContentHeight(1000.0);

  scroll.setContentY(500.0);
  assert(std::abs(scroll.contentY() - 500.0) < 1e-4);

  // Shrink content height -> contentY clamps to maxY = 300 - 200 = 100
  scroll.setContentHeight(300.0);
  assert(std::abs(scroll.contentY() - 100.0) < 1e-4);

  // Reset to 0 immediately without sticking
  scroll.setContentY(0.0);
  assert(std::abs(scroll.contentY()) < 1e-4);
}

void testTouchpadZeroDeltaNoDiscreteJump() {
  detail::SmoothScrollArea scroll;
  scroll.setSize(QSizeF(300.0, 200.0));
  scroll.setContentHeight(1000.0);
  scroll.setContentY(0.0);

  QWheelEvent ev(QPointF(50.0, 50.0), QPointF(50.0, 50.0),
                 QPoint(0, 0), QPoint(0, -15),
                 Qt::NoButton, Qt::NoModifier,
                 Qt::ScrollUpdate, false);
  scroll.wheelEvent(&ev);

  // Touchpad fallback scales (-15/120)*60 = 7.5 dp (snapped), NOT a 115 dp discrete wheel jump.
  assert(scroll.contentY() < 20.0);
  assert(scroll.contentY() < 115.0);

  // Pure zero-delta touchpad update must not move contentY at all
  const qreal yBefore = scroll.contentY();
  QWheelEvent zeroEv(QPointF(50.0, 50.0), QPointF(50.0, 50.0),
                     QPoint(0, 0), QPoint(0, 0),
                     Qt::NoButton, Qt::NoModifier,
                     Qt::ScrollUpdate, false);
  scroll.wheelEvent(&zeroEv);
  assert(std::abs(scroll.contentY() - yBefore) < 1e-4);
}

// ---------------------------------------------------------------------------
// 4. TextInputItem Behavioral Parity
// ---------------------------------------------------------------------------

void testPasswordSurrogateAndWordPrivacy() {
  detail::TextInputItem input;
  input.setSize(QSizeF(300.0, 32.0));
  input.setEchoMode(detail::TextInputItem::Password);

  const QString sample = QStringLiteral("hello 🌍 world");
  input.setText(sample);

  // ImHints must advertise HiddenText and suppress surrounding text leakage
  const int hints = input.inputMethodQuery(Qt::ImHints).toInt();
  assert((hints & Qt::ImhHiddenText) != 0);
  assert(input.inputMethodQuery(Qt::ImSurroundingText).toString().isEmpty());

  // Locate the UTF-16 interior of the surrogate pair for 🌍
  int surrogateMid = -1;
  for (int i = 0; i + 1 < static_cast<int>(sample.size()); ++i) {
    if (sample[i].isHighSurrogate() && sample[i + 1].isLowSurrogate()) {
      surrogateMid = i + 1;
      break;
    }
  }
  assert(surrogateMid > 0);

  // setCursorPosition / select must never land inside a UTF-16 surrogate pair
  input.setCursorPosition(surrogateMid);
  assert(input.cursorPosition() != surrogateMid);

  input.select(surrogateMid, surrogateMid);
  assert(input.cursorPosition() != surrogateMid);
  assert(input.inputMethodQuery(Qt::ImAnchorPosition).toInt() != surrogateMid);

  input.select(0, surrogateMid);
  assert(input.cursorPosition() != surrogateMid);

  // Ctrl+Left / Ctrl+Right in Password mode jump to 0 / len without stopping at spaces
  const int len = static_cast<int>(sample.size());
  input.setCursorPosition(len);
  QKeyEvent ctrlLeft(QEvent::KeyPress, Qt::Key_Left, Qt::ControlModifier);
  QCoreApplication::sendEvent(&input, &ctrlLeft);
  assert(ctrlLeft.isAccepted());
  assert(input.cursorPosition() == 0);

  QKeyEvent ctrlRight(QEvent::KeyPress, Qt::Key_Right, Qt::ControlModifier);
  QCoreApplication::sendEvent(&input, &ctrlRight);
  assert(ctrlRight.isAccepted());
  assert(input.cursorPosition() == len);
}

void testImePreeditAndNegativeReplacement() {
  detail::TextInputItem input;
  input.setSize(QSizeF(300.0, 32.0));
  input.setText(QStringLiteral("abcdef"));
  input.setCursorPosition(3);

  // Preedit with Cursor attribute at offset 2
  {
    QList<QInputMethodEvent::Attribute> attrs;
    attrs.append(QInputMethodEvent::Attribute(QInputMethodEvent::Cursor, 2, 1, QVariant()));
    QInputMethodEvent preeditEv(QStringLiteral("nihao"), attrs);
    QCoreApplication::sendEvent(&input, &preeditEv);
    assert(preeditEv.isAccepted());
    assert(input.hasPreedit());

    const QRectF cursorRect = input.inputMethodQuery(Qt::ImCursorRectangle).toRectF();
    assert(cursorRect.isValid());
    assert(cursorRect.width() > 0.0);
    assert(cursorRect.height() > 0.0);
  }

  // focusOutEvent clears active preedit
  {
    QFocusEvent focusOut(QEvent::FocusOut, Qt::OtherFocusReason);
    QCoreApplication::sendEvent(&input, &focusOut);
    assert(!input.hasPreedit());
  }

  // Negative replacementStart = -10, replacementLength = 2 at cursor 1 must not over-delete
  {
    input.setText(QStringLiteral("abcdef"));
    input.setCursorPosition(1);
    QInputMethodEvent commitNeg;
    commitNeg.setCommitString(QString(), -10, 2);
    QCoreApplication::sendEvent(&input, &commitNeg);
    assert(commitNeg.isAccepted());
    assert(input.text() == QStringLiteral("abcdef"));

    // With non-empty commit, inserts cleanly at clamped 0 without deleting existing text
    input.setCursorPosition(1);
    QInputMethodEvent commitNegInsert;
    commitNegInsert.setCommitString(QStringLiteral("Z"), -10, 2);
    QCoreApplication::sendEvent(&input, &commitNegInsert);
    assert(commitNegInsert.isAccepted());
    assert(input.text() == QStringLiteral("Zabcdef"));
  }

  // CRLF in commit string is sanitized to spaces (no raw \r or \n in single-line input)
  {
    input.setText(QStringLiteral("ab"));
    input.setCursorPosition(1);
    QInputMethodEvent crlfEv;
    crlfEv.setCommitString(QStringLiteral("x\r\ny"));
    QCoreApplication::sendEvent(&input, &crlfEv);
    assert(crlfEv.isAccepted());
    assert(!input.text().contains(QLatin1Char('\r')));
    assert(!input.text().contains(QLatin1Char('\n')));
    assert(input.text() == QStringLiteral("ax  yb"));
  }
}

void testUndoSelectionReplaceAndCursorBreak() {
  detail::TextInputItem input;
  input.setSize(QSizeF(300.0, 32.0));

  auto typeChar = [&input](int key, const QString& ch) {
    QKeyEvent ev(QEvent::KeyPress, key, Qt::NoModifier, ch);
    QCoreApplication::sendEvent(&input, &ev);
    assert(ev.isAccepted());
  };

  typeChar(Qt::Key_A, QStringLiteral("a"));
  typeChar(Qt::Key_B, QStringLiteral("b"));
  typeChar(Qt::Key_C, QStringLiteral("c"));
  assert(input.text() == QStringLiteral("abc"));

  // Select all and replace with "z"; undo must restore "abc" (not coalesce away!)
  input.selectAll();
  typeChar(Qt::Key_Z, QStringLiteral("z"));
  assert(input.text() == QStringLiteral("z"));
  assert(input.canUndo());

  input.undo();
  assert(input.text() == QStringLiteral("abc"));

  // Cursor movement breaks insert coalescing too
  input.setCursorPosition(1);
  typeChar(Qt::Key_Exclam, QStringLiteral("!"));
  assert(input.text() == QStringLiteral("a!bc"));
  input.undo();
  assert(input.text() == QStringLiteral("abc"));
}

void testMixedBidiSelectionRuns() {
  detail::TextInputItem input;
  QFont f(QStringLiteral("Geist"));
  f.setStyleHint(QFont::SansSerif);
  f.setPixelSize(16);
  input.setFont(f);
  input.setSize(QSizeF(400.0, 36.0));

  const QString bidi = QStringLiteral("hello مرحبا world");
  input.setText(bidi);

  // Logical [2, 9) selects LTR "llo " (indices 2..5) + RTL "مرح" (indices 6..8),
  // leaving RTL "با" (indices 9..10) unselected visually between the two selected runs.
  input.select(2, 9);
  const auto ranges = input.visualSelectionRanges();
  assert(ranges.size() == 2);
  assert(ranges[0].second > ranges[0].first);
  assert(ranges[1].second > ranges[1].first);
  assert(ranges[0].second + 0.5 < ranges[1].first);

  // Verify the child selection rects created at z == 0 match the 2 visual segments
  int visibleSelRects = 0;
  for (QQuickItem* child : input.childItems()) {
    if (child && child->z() == 0.0 && child->isVisible() && child->width() > 0.0) {
      ++visibleSelRects;
    }
  }
  assert(visibleSelRects == 2);

  // Verify total visual width matches the sum of individual selected character spans
  QTextLayout refLayout(bidi, f);
  refLayout.beginLayout();
  QTextLine refLine = refLayout.createLine();
  assert(refLine.isValid());
  refLayout.endLayout();

  qreal expectedW = 0.0;
  for (int i = 2; i < 9; ++i) {
    const qreal xl = refLine.cursorToX(i, QTextLine::Leading);
    const qreal xt = refLine.cursorToX(i, QTextLine::Trailing);
    expectedW += std::abs(xt - xl);
  }
  const qreal actualW = (ranges[0].second - ranges[0].first) + (ranges[1].second - ranges[1].first);
  assert(std::abs(actualW - expectedW) <= 1.0);

  // Pure LTR selection collapses to a single contiguous visual interval and hides extra rect
  input.select(0, 5);
  const auto ltrRanges = input.visualSelectionRanges();
  assert(ltrRanges.size() == 1);
  int visibleAfterLtr = 0;
  for (QQuickItem* child : input.childItems()) {
    if (child && child->z() == 0.0 && child->isVisible()) {
      ++visibleAfterLtr;
    }
  }
  assert(visibleAfterLtr == 1);

  // Deselect hides all selection rects and returns empty ranges
  input.deselect();
  assert(input.visualSelectionRanges().empty());
  for (QQuickItem* child : input.childItems()) {
    if (child && child->z() == 0.0) {
      assert(!child->isVisible());
    }
  }
}

void testReadOnlyAndShortcutBubbling() {
  detail::TextInputItem input;
  input.setSize(QSizeF(300.0, 32.0));
  input.setText(QStringLiteral("hello"));

  // Ctrl+Shift+C must NOT be accepted (bubbles up to app/terminal shortcuts)
  {
    QKeyEvent ctrlShiftC(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    QCoreApplication::sendEvent(&input, &ctrlShiftC);
    assert(!ctrlShiftC.isAccepted());
  }

  // Read-only mode blocks mutations while still permitting Ctrl+A selection
  input.setReadOnly(true);
  assert(input.isReadOnly());

  {
    QKeyEvent typeX(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QCoreApplication::sendEvent(&input, &typeX);
    assert(!typeX.isAccepted());
    assert(input.text() == QStringLiteral("hello"));
  }
  {
    QKeyEvent bs(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
    QCoreApplication::sendEvent(&input, &bs);
    assert(!bs.isAccepted());
    assert(input.text() == QStringLiteral("hello"));
  }
  {
    input.setCursorPosition(0);
    QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    QCoreApplication::sendEvent(&input, &del);
    assert(!del.isAccepted());
    assert(input.text() == QStringLiteral("hello"));
  }
  {
    QKeyEvent ctrlA(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
    QCoreApplication::sendEvent(&input, &ctrlA);
    assert(ctrlA.isAccepted());
    assert(input.inputMethodQuery(Qt::ImCurrentSelection).toString() == QStringLiteral("hello"));
    assert(input.inputMethodQuery(Qt::ImAnchorPosition).toInt() == 0);
    assert(input.cursorPosition() == 5);
  }
}

// ---------------------------------------------------------------------------
// 5. ContinuousRect Geometry Parity
// ---------------------------------------------------------------------------

void testContinuousRectPaths() {
  auto verifyPathBounds = [](const QPainterPath& path, qreal w, qreal h) {
    assert(!path.isEmpty());
    assert(path.elementCount() >= 4);
    const QRectF br = path.boundingRect();
    assert(br.isValid());
    assert(br.width() > 0.0 && br.height() > 0.0);
    constexpr qreal kEps = 1e-3;
    assert(br.left() >= -kEps);
    assert(br.top() >= -kEps);
    assert(br.right() <= w + kEps);
    assert(br.bottom() <= h + kEps);
    for (int i = 0; i < path.elementCount(); ++i) {
      const QPainterPath::Element el = path.elementAt(i);
      assert(std::isfinite(el.x) && std::isfinite(el.y));
      assert(el.x >= -kEps && el.x <= w + kEps);
      assert(el.y >= -kEps && el.y <= h + kEps);
    }
    assert(path.contains(QPointF(w * 0.5, h * 0.5)));
  };

  // Sharp (r = 0)
  {
    const QPainterPath p = detail::buildContinuousRectPath(QRectF(0.0, 0.0, 100.0, 40.0), 0.0);
    verifyPathBounds(p, 100.0, 40.0);
    assert(p.contains(QPointF(0.5, 0.5)));
  }

  // Uniform rounded (r = 12) - both Continuous and Circular
  {
    const QPainterPath pCont = detail::buildContinuousRectPath(
        QRectF(0.0, 0.0, 100.0, 40.0), 12.0, CornerCurve::Continuous);
    verifyPathBounds(pCont, 100.0, 40.0);
    assert(!pCont.contains(QPointF(0.2, 0.2)));

    const QPainterPath pCirc = detail::buildContinuousRectPath(
        QRectF(0.0, 0.0, 100.0, 40.0), 12.0, CornerCurve::Circular);
    verifyPathBounds(pCirc, 100.0, 40.0);
    assert(!pCirc.contains(QPointF(0.2, 0.2)));
  }

  // Full pill (r = 20 on 100x40)
  {
    const QPainterPath pill = detail::buildContinuousRectPath(QRectF(0.0, 0.0, 100.0, 40.0), 20.0);
    verifyPathBounds(pill, 100.0, 40.0);
    assert(!pill.contains(QPointF(0.5, 0.5)));
    assert(!pill.contains(QPointF(99.5, 39.5)));
  }

  // Circle (r = 20 on 40x40)
  {
    const QPainterPath circle = detail::buildContinuousRectPath(QRectF(0.0, 0.0, 40.0, 40.0), 20.0);
    verifyPathBounds(circle, 40.0, 40.0);
    assert(!circle.contains(QPointF(0.5, 0.5)));
    assert(!circle.contains(QPointF(39.5, 0.5)));
    assert(!circle.contains(QPointF(39.5, 39.5)));
    assert(!circle.contains(QPointF(0.5, 39.5)));
  }

  // Asymmetric (rTL = 40, rTR = 0, rBR = 0, rBL = 0 on 100x40)
  {
    const detail::CornerRadii4 asymRadii{40.0, 0.0, 0.0, 0.0};
    const QPainterPath asym =
        detail::buildContinuousRectPath(QRectF(0.0, 0.0, 100.0, 40.0), asymRadii);
    verifyPathBounds(asym, 100.0, 40.0);
    assert(!asym.contains(QPointF(0.5, 0.5)));
    assert(asym.contains(QPointF(99.5, 0.5)));
    assert(asym.contains(QPointF(99.5, 39.5)));
    assert(asym.contains(QPointF(0.5, 39.5)));
  }
}

} // namespace

int main(int argc, char* argv[]) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  configureProcessDefaults();
  QGuiApplication app(argc, argv);

  testSubpixelBinsMonotonic();
  testLcdSubpixelGlyphMask();
  testPhysicalFontScaling();
  testTextItemLayoutAndWrapping();

  testRapidClicksWithoutDoubleClickListener();
  testDoubleClickWithListenerSuppressesSecondClick();
  testUnacceptedButtonIgnored();
  testDragOutAndUngrabClearHover();
  testDestroyInReleasedNoCrash();

  testProgrammaticScrollAndShrinkClamp();
  testTouchpadZeroDeltaNoDiscreteJump();

  testPasswordSurrogateAndWordPrivacy();
  testImePreeditAndNegativeReplacement();
  testUndoSelectionReplaceAndCursorBreak();
  testMixedBidiSelectionRuns();
  testReadOnlyAndShortcutBubbling();

  testContinuousRectPaths();

  std::cout << "tst_primitives: passed\n";
  return 0;
}
