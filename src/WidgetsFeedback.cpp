// LerpKit Feedback, Status, Progress & Dialog Widgets:
// Banner, InlineMessage, Avatar, StatusPage, ProgressBar, Spinner, Alert/About/BottomSheet Dialogs.
#include "lerp/kit/Widgets.hpp"
#include "MotionAndShadow.hpp"

#include <QColor>
#include <QDesktopServices>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lerp::kit {

namespace {

inline QColor alphaBlend(const QColor& base, int alpha) {
  QColor c = base;
  c.setAlpha(std::clamp(alpha, 0, 255));
  return c;
}

// Desaturated avatar palette tuned for dark and light surfaces.
constexpr std::array<const char*, 12> kAvatarSwatches = {
    "#3584E4", "#2190A4", "#3A944A", "#AE7B03",
    "#C01C28", "#9141AC", "#63452C", "#5E5C64",
    "#1C71D8", "#2EC27E", "#E66100", "#813D9C",
};

std::uint32_t fnv1a(const QString& s) noexcept {
  std::uint32_t h = 2166136261u;
  for (QChar ch : s) {
    h ^= static_cast<std::uint32_t>(ch.unicode());
    h *= 16777619u;
  }
  return h;
}

struct ToneColors {
  QColor bg;
  QColor border;
  ColorRole accentRole;
  IconId defaultIcon;
};

ToneColors resolveToneColors(MessageTone tone) {
  const bool dark = Theme::instance().isDark();
  switch (tone) {
    case MessageTone::Info:
      return {resolveColor(ColorRole::SurfaceHigh), resolveColor(ColorRole::Border), ColorRole::TextMuted, IconId::Info};
    case MessageTone::Accent: {
      const QColor c = resolveColor(ColorRole::Accent);
      return {alphaBlend(c, dark ? 24 : 18), alphaBlend(c, dark ? 52 : 44), ColorRole::Text, IconId::Info};
    }
    case MessageTone::Positive: {
      const QColor c = resolveColor(ColorRole::Success);
      return {alphaBlend(c, dark ? 20 : 16), alphaBlend(c, dark ? 48 : 40), ColorRole::Success, IconId::CircleCheck};
    }
    case MessageTone::Warning: {
      const QColor c = resolveColor(ColorRole::Warning);
      return {alphaBlend(c, dark ? 22 : 18), alphaBlend(c, dark ? 52 : 44), ColorRole::Warning, IconId::Bell};
    }
    case MessageTone::Danger: {
      const QColor c = resolveColor(ColorRole::Danger);
      return {alphaBlend(c, dark ? 22 : 18), alphaBlend(c, dark ? 52 : 44), ColorRole::Danger, IconId::XCircle};
    }
  }
  return {resolveColor(ColorRole::SurfaceHigh), resolveColor(ColorRole::Border), ColorRole::TextMuted, IconId::Info};
}

} // namespace

// Banner
Banner::Banner(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(Tokens::Space::Md);
  setPadding(8.0, Tokens::Space::Lg);
  setMinHeight(42.0);

  m_icon = new Icon();
  m_icon->setIcon(IconId::Info);
  m_icon->setSize(16.0);
  addChild(m_icon, 0.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::BodySm);
  m_titleLbl->setFontWeight(QFont::Medium);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setElide(TextElide::Right);
  addChild(m_titleLbl, 1.0);

  m_actionBtn = new Button();
  m_actionBtn->setFontSize(Tokens::Type::Label);
  m_actionBtn->setVariant(ButtonVariant::Subtle);
  m_actionBtn->setRadius(Tokens::Radius::Md);
  m_actionBtn->setControlHeight(Tokens::ControlSize::Sm);
  m_actionBtn->setVisibleInLayout(false);
  m_actionBtn->setOnClick([this]() { if (m_onAction) m_onAction(); });
  addChild(m_actionBtn, 0.0);

  m_dismissBtn = makeIconButton(IconId::X, [this]() {
    setRevealed(false);
    if (m_onDismiss) m_onDismiss();
  }, 24.0, 13.0, ButtonVariant::Ghost, true);
  m_dismissBtn->setVisibleInLayout(false);
  addChild(m_dismissBtn, 0.0);

  connect(&Theme::instance(), &Theme::changed, this, &Banner::syncTheme);
  syncTheme();
}

void Banner::setTitle(const QString& title) { m_titleLbl->setText(title); }
void Banner::setIcon(IconId icon) { m_icon->setIcon(icon); m_icon->setVisibleInLayout(icon != IconId::None); }
void Banner::setTone(MessageTone tone) { m_tone = tone; syncTheme(); }
void Banner::setButtonLabel(const QString& label) { m_actionBtn->setText(label); m_actionBtn->setVisibleInLayout(!label.isEmpty()); }
void Banner::setDismissible(bool dismissible) { m_dismissible = dismissible; m_dismissBtn->setVisibleInLayout(dismissible); }
void Banner::setRevealed(bool revealed) {
  if (m_revealed == revealed) return;
  m_revealed = revealed;
  Motion::revealHeight(this, revealed, 0.0, 190);
}
void Banner::setOnButtonClicked(std::function<void()> cb) { m_onAction = std::move(cb); }
void Banner::setOnDismissed(std::function<void()> cb) { m_onDismiss = std::move(cb); }

void Banner::syncTheme() {
  const auto tc = resolveToneColors(m_tone);
  const QColor bg = (m_tone == MessageTone::Info) ? resolveColor(ColorRole::Surface) : tc.bg;
  setCustomBackground(bg, Tokens::Radius::Lg);
  m_icon->setColorRole(tc.accentRole);
}

// InlineMessage
InlineMessage::InlineMessage(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Start);
  setSpacing(Tokens::Space::Md);
  setPadding(12.0, Tokens::Space::Lg);

  m_icon = new Icon();
  m_icon->setSize(18.0);
  addChild(m_icon, 0.0);

  auto* col = new FlexItem(FlexDirection::Column);
  col->setSpacing(4.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::BodySm);
  m_titleLbl->setFontWeight(QFont::DemiBold);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setVisibleInLayout(false);
  col->addChild(m_titleLbl, 0.0);

  m_textLbl = new Label();
  m_textLbl->setFontSize(Tokens::Type::Label);
  m_textLbl->setColorRole(ColorRole::TextSecondary);
  m_textLbl->setElide(TextElide::Right);
  col->addChild(m_textLbl, 0.0);

  m_actionsRow = new FlexItem(FlexDirection::Row);
  m_actionsRow->setSpacing(Tokens::Space::Sm);
  m_actionsRow->setPadding(4.0, 0.0);
  m_actionsRow->setVisibleInLayout(false);
  col->addChild(m_actionsRow, 0.0);
  addChild(col, 1.0);

  m_dismissBtn = makeIconButton(IconId::X, [this]() { setRevealed(false); }, 24.0, 13.0, ButtonVariant::Ghost, true);
  m_dismissBtn->setVisibleInLayout(false);
  addChild(m_dismissBtn, 0.0);

  connect(&Theme::instance(), &Theme::changed, this, &InlineMessage::syncTheme);
  syncTheme();
}

void InlineMessage::setTitle(const QString& title) { m_titleLbl->setText(title); m_titleLbl->setVisibleInLayout(!title.isEmpty()); }
void InlineMessage::setText(const QString& text) { m_textLbl->setText(text); }
void InlineMessage::setTone(MessageTone tone) { m_tone = tone; syncTheme(); }
void InlineMessage::setIcon(IconId icon) { m_customIcon = (icon != IconId::None); m_icon->setIcon(icon); }
void InlineMessage::setDismissible(bool dismissible) { m_dismissBtn->setVisibleInLayout(dismissible); }
void InlineMessage::setRevealed(bool revealed) {
  Motion::revealHeight(this, revealed, 0.0, 190);
}

void InlineMessage::addAction(const QString& label, std::function<void()> onClick) {
  auto* b = new Button();
  b->setText(label);
  b->setFontSize(Tokens::Type::Label);
  b->setVariant(ButtonVariant::Subtle);
  b->setRadius(Tokens::Radius::Md);
  b->setControlHeight(Tokens::ControlSize::Sm);
  b->setOnClick(std::move(onClick));
  m_actionsRow->addChild(b, 0.0);
  m_actionsRow->setVisibleInLayout(true);
}

void InlineMessage::clearActions() {
  m_actionsRow->clearChildren();
  m_actionsRow->setVisibleInLayout(false);
}

void InlineMessage::syncTheme() {
  const auto tc = resolveToneColors(m_tone);
  setCustomBackground(tc.bg, Tokens::Radius::Xl);
  if (!m_customIcon) m_icon->setIcon(tc.defaultIcon);
  m_icon->setColorRole(tc.accentRole);
}

// Avatar
Avatar::Avatar(QQuickItem* parent)
    : QQuickPaintedItem(parent) {
  setAntialiasing(true);
  setRenderTarget(QQuickPaintedItem::Image);
  setSize(40.0);
  connect(&Theme::instance(), &Theme::changed, this, [this]() { update(); });
  detail::watchWindowActive(this, [this](bool) { update(); });
}

void Avatar::setText(const QString& name) { if (m_text == name) return; m_text = name; update(); }
void Avatar::setImage(const QImage& image) { m_image = image; update(); }
void Avatar::setSize(qreal diameter) {
  m_size = std::max<qreal>(16.0, diameter);
  setImplicitWidth(m_size);
  setImplicitHeight(m_size);
  setWidth(m_size);
  setHeight(m_size);
  update();
}
void Avatar::setShowInitials(bool show) { m_showInitials = show; update(); }
void Avatar::setCustomColor(const QColor& color) { m_customColor = color; update(); }

void Avatar::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickPaintedItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) update();
}

QString Avatar::computeInitials() const {
  const QString trimmed = m_text.trimmed();
  if (trimmed.isEmpty()) return {};
  const QStringList parts = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  if (parts.size() >= 2) {
    return (QString(parts.front().front()) + QString(parts.back().front())).toUpper();
  }
  return trimmed.left(std::min<qsizetype>(2, trimmed.size())).toUpper();
}

QColor Avatar::resolvedFillColor() const {
  if (m_customColor.isValid()) return m_customColor;
  if (m_text.trimmed().isEmpty()) return resolveColor(ColorRole::SurfaceHighest);
  const std::uint32_t idx = fnv1a(m_text.trimmed().toLower()) % static_cast<std::uint32_t>(kAvatarSwatches.size());
  return QColor(QString::fromLatin1(kAvatarSwatches[idx]));
}

void Avatar::paint(QPainter* p) {
  if (!p) return;
  const qreal d = std::min(width(), height());
  if (d <= 2.0) return;
  const QRectF r((width() - d) * 0.5, (height() - d) * 0.5, d, d);

  p->setRenderHint(QPainter::Antialiasing, true);
  p->setRenderHint(QPainter::SmoothPixmapTransform, true);
  p->setRenderHint(QPainter::TextAntialiasing, true);

  QPainterPath clip;
  clip.addEllipse(r.adjusted(0.5, 0.5, -0.5, -0.5));
  p->save();
  p->setClipPath(clip);
  if (!m_image.isNull()) {
    const qreal imgRatio = static_cast<qreal>(m_image.width()) / std::max(1, m_image.height());
    QRectF src;
    if (imgRatio > 1.0) {
      const qreal cw = static_cast<qreal>(m_image.height());
      src = QRectF((m_image.width() - cw) * 0.5, 0.0, cw, cw);
    } else {
      const qreal ch = static_cast<qreal>(m_image.width());
      src = QRectF(0.0, (m_image.height() - ch) * 0.5, ch, ch);
    }
    p->drawImage(r, m_image, src);
  } else {
    const QColor fill = resolvedFillColor();
    p->fillRect(r, fill);
    const QString init = m_showInitials ? computeInitials() : QString();
    if (!init.isEmpty()) {
      QFont f(Theme::instance().fontFamily());
      f.setPixelSize(std::max(10, static_cast<int>(std::round(d * 0.38))));
      f.setWeight(QFont::DemiBold);
      p->setFont(f);
      p->setPen(Theme::readableOn(fill));
      p->drawText(r, Qt::AlignCenter, init);
    }
  }
  p->restore();
}

// StatusPage
StatusPage::StatusPage(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  setAlign(FlexAlign::Center);
  setJustify(FlexJustify::Center);

  m_iconCircle = new FlexItem(FlexDirection::Row);
  m_iconCircle->setAlign(FlexAlign::Center);
  m_iconCircle->setJustify(FlexJustify::Center);
  m_iconCircle->setBackground(ColorRole::SurfaceHigh, Tokens::Radius::Pill);
  m_icon = new Icon();
  m_icon->setIcon(IconId::Sparkles);
  m_icon->setColorRole(ColorRole::TextMuted);
  m_iconCircle->addChild(m_icon, 0.0);
  addChild(m_iconCircle, 0.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontWeight(QFont::DemiBold);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setTextAlign(TextAlign::Center);
  addChild(m_titleLbl, 0.0);

  m_descLbl = new Label();
  m_descLbl->setColorRole(ColorRole::TextMuted);
  m_descLbl->setTextAlign(TextAlign::Center);
  m_descLbl->setWrap(true);
  m_descLbl->setMaxLines(4);
  m_descLbl->setFixedWidth(380.0);
  m_descLbl->setVisibleInLayout(false);
  addChild(m_descLbl, 0.0);

  m_actionsRow = new FlexItem(FlexDirection::Row);
  m_actionsRow->setAlign(FlexAlign::Center);
  m_actionsRow->setJustify(FlexJustify::Center);
  m_actionsRow->setSpacing(Tokens::Space::Sm);
  m_actionsRow->setVisibleInLayout(false);

  m_primaryBtn = new Button();
  m_primaryBtn->setVariant(ButtonVariant::Primary);
  m_primaryBtn->setFontSize(Tokens::Type::BodySm);
  m_primaryBtn->setControlHeight(Tokens::ControlSize::Lg);
  m_primaryBtn->setRadius(Tokens::Radius::Pill);
  m_primaryBtn->setVisibleInLayout(false);
  m_actionsRow->addChild(m_primaryBtn, 0.0);

  m_secondaryBtn = new Button();
  m_secondaryBtn->setVariant(ButtonVariant::Subtle);
  m_secondaryBtn->setFontSize(Tokens::Type::BodySm);
  m_secondaryBtn->setControlHeight(Tokens::ControlSize::Lg);
  m_secondaryBtn->setRadius(Tokens::Radius::Pill);
  m_secondaryBtn->setVisibleInLayout(false);
  m_actionsRow->addChild(m_secondaryBtn, 0.0);
  addChild(m_actionsRow, 0.0);
  syncLayout();
}

void StatusPage::setIcon(IconId icon, ColorRole colorRole) {
  m_icon->setIcon(icon);
  m_icon->setColorRole(colorRole);
  m_iconCircle->setVisibleInLayout(icon != IconId::None);
}
void StatusPage::setTitle(const QString& title) { m_titleLbl->setText(title); }
void StatusPage::setDescription(const QString& description) {
  m_descLbl->setText(description);
  m_descLbl->setVisibleInLayout(!description.isEmpty());
}
void StatusPage::setCompact(bool compact) { m_compact = compact; syncLayout(); }

void StatusPage::setPrimaryAction(const QString& label, std::function<void()> onClick) {
  const bool want = !label.isEmpty();
  m_primaryBtn->setProperty("_lerpWantVis", want);
  m_primaryBtn->setText(label);
  m_primaryBtn->setOnClick(std::move(onClick));
  m_primaryBtn->setVisibleInLayout(want);
  const bool any = m_primaryBtn->property("_lerpWantVis").toBool()
                || m_secondaryBtn->property("_lerpWantVis").toBool();
  m_actionsRow->setVisibleInLayout(any);
}

void StatusPage::setSecondaryAction(const QString& label, std::function<void()> onClick) {
  const bool want = !label.isEmpty();
  m_secondaryBtn->setProperty("_lerpWantVis", want);
  m_secondaryBtn->setText(label);
  m_secondaryBtn->setOnClick(std::move(onClick));
  m_secondaryBtn->setVisibleInLayout(want);
  const bool any = m_primaryBtn->property("_lerpWantVis").toBool()
                || m_secondaryBtn->property("_lerpWantVis").toBool();
  m_actionsRow->setVisibleInLayout(any);
}

void StatusPage::setExtraChild(QQuickItem* child) {
  if (m_extraChild == child) return;
  if (m_extraChild) { removeChild(m_extraChild); m_extraChild->deleteLater(); }
  m_extraChild = child;
  if (m_extraChild) addChild(m_extraChild, 0.0);
}

void StatusPage::syncLayout() {
  const qreal circle = m_compact ? 48.0 : 64.0;
  m_iconCircle->setFixedWidth(circle);
  m_iconCircle->setFixedHeight(circle);
  m_icon->setSize(m_compact ? 22.0 : 28.0);
  m_titleLbl->setFontSize(m_compact ? Tokens::Type::Title : Tokens::Type::Metric);
  m_descLbl->setFontSize(m_compact ? Tokens::Type::Label : Tokens::Type::BodySm);
  setSpacing(m_compact ? Tokens::Space::Sm : Tokens::Space::Md);
  setPadding(m_compact ? Tokens::Space::Xl : Tokens::Space::Hero, Tokens::Space::Xl);
  markLayoutDirty();
}

// ProgressBar
ProgressBar::ProgressBar(QQuickItem* parent)
    : QQuickPaintedItem(parent) {
  setAntialiasing(true);
  setRenderTarget(QQuickPaintedItem::Image);
  setImplicitWidth(160.0);
  setImplicitHeight(m_barHeight);

  m_timer = new QTimer(this);
  m_timer->setInterval(16);
  connect(m_timer, &QTimer::timeout, this, [this]() {
    m_phase = std::fmod(m_phase + 0.018, 1.0);
    update();
  });
  connect(&Theme::instance(), &Theme::changed, this, [this]() { update(); });
  detail::watchWindowActive(this, [this](bool) { update(); });
}

void ProgressBar::setFraction(double ratio01) {
  const double next = std::clamp(ratio01, 0.0, 1.0);
  m_fraction = next;
  if (!isVisible() || !window() || Theme::instance().reduceMotion()) {
    detail::stopTaggedAnim(this, "pb_frac");
    m_displayFraction = next;
    update();
    return;
  }
  QPointer<ProgressBar> self(this);
  detail::animateScalar(this, "pb_frac", m_displayFraction, next, 160, QEasingCurve::OutCubic,
                        [self](qreal v) {
                          if (!self) return;
                          self->m_displayFraction = v;
                          self->update();
                        });
}
void ProgressBar::setIndeterminate(bool indeterminate) {
  if (m_indeterminate == indeterminate) return;
  m_indeterminate = indeterminate;
  syncTimer();
  update();
}
void ProgressBar::setColorRole(ColorRole role) { m_colorRole = role; update(); }
void ProgressBar::setBarHeight(qreal h) {
  m_barHeight = std::max<qreal>(3.0, h);
  setImplicitHeight(m_showText ? (m_barHeight + 18.0) : m_barHeight);
  update();
}
void ProgressBar::setShowText(bool show) {
  m_showText = show;
  setImplicitHeight(m_showText ? (m_barHeight + 18.0) : m_barHeight);
  update();
}
void ProgressBar::setText(const QString& text) { m_text = text; update(); }

void ProgressBar::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickPaintedItem::itemChange(change, value);
  if (change == ItemVisibleHasChanged || change == ItemSceneChange) syncTimer();
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) update();
}

void ProgressBar::syncTimer() {
  const bool run = m_indeterminate && !Theme::instance().reduceMotion() && isVisible() && window() != nullptr;
  if (run && !m_timer->isActive()) m_timer->start();
  else if (!run && m_timer->isActive()) m_timer->stop();
}

void ProgressBar::paint(QPainter* p) {
  if (!p || width() < 4.0) return;
  p->setRenderHint(QPainter::Antialiasing, true);
  p->setRenderHint(QPainter::TextAntialiasing, true);

  qreal barY = (height() - m_barHeight) * 0.5;
  if (m_showText) {
    const QString label = m_text.isEmpty()
                              ? (m_indeterminate ? QStringLiteral("Working…")
                                                 : QStringLiteral("%1%").arg(static_cast<int>(std::round(m_fraction * 100.0))))
                              : m_text;
    QFont f(Theme::instance().fontFamily());
    f.setPixelSize(Tokens::Type::Caption);
    f.setWeight(QFont::Medium);
    p->setFont(f);
    p->setPen(resolveColor(ColorRole::TextMuted));
    p->drawText(QRectF(0.0, 0.0, width(), 14.0), Qt::AlignLeft | Qt::AlignVCenter, label);
    barY = 18.0;
  }

  const QRectF track(0.0, barY, width(), m_barHeight);
  const qreal r = m_barHeight * 0.5;
  p->setPen(Qt::NoPen);
  p->setBrush(resolveColor(ColorRole::SurfaceHighest));
  p->drawRoundedRect(track, r, r);

  const bool winActive = detail::isItemWindowActive(this);
  const bool dark = Theme::instance().isDark();
  const ColorRole effRole = (!winActive && m_colorRole == ColorRole::Accent)
      ? (dark ? ColorRole::SurfaceHighest : ColorRole::BorderStrong)
      : m_colorRole;
  p->setBrush(resolveColor(effRole));
  if (m_indeterminate) {
    const qreal segW = width() * 0.34;
    const qreal travel = width() + segW;
    const qreal eased = 0.5 - 0.5 * std::cos(m_phase * 2.0 * M_PI);
    const qreal x = -segW + travel * eased;
    QPainterPath clip;
    clip.addRoundedRect(track, r, r);
    p->save();
    p->setClipPath(clip);
    p->drawRoundedRect(QRectF(x, barY, segW, m_barHeight), r, r);
    p->restore();
  } else if (m_displayFraction > 0.001) {
    const qreal fw = std::max(m_barHeight, width() * m_displayFraction);
    p->drawRoundedRect(QRectF(0.0, barY, std::min(width(), fw), m_barHeight), r, r);
  }
}

// Spinner
Spinner::Spinner(QQuickItem* parent)
    : QQuickPaintedItem(parent) {
  setAntialiasing(true);
  setRenderTarget(QQuickPaintedItem::Image);
  setSize(20.0);

  m_timer = new QTimer(this);
  m_timer->setInterval(16);
  connect(m_timer, &QTimer::timeout, this, [this]() {
    m_angle = std::fmod(m_angle + 6.5, 360.0);
    update();
  });
  connect(&Theme::instance(), &Theme::changed, this, [this]() { update(); });
  detail::watchWindowActive(this, [this](bool) { update(); });
}

void Spinner::setSize(qreal diameter) {
  m_size = std::max<qreal>(12.0, diameter);
  setImplicitWidth(m_size);
  setImplicitHeight(m_size);
  setWidth(m_size);
  setHeight(m_size);
  update();
}
void Spinner::setStrokeWidth(qreal px) { m_stroke = std::max<qreal>(1.0, px); update(); }
void Spinner::setColorRole(ColorRole role) { m_colorRole = role; update(); }
void Spinner::setSpinning(bool spinning) { m_spinning = spinning; syncTimer(); update(); }

void Spinner::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickPaintedItem::itemChange(change, value);
  if (change == ItemVisibleHasChanged || change == ItemSceneChange) syncTimer();
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) update();
}

void Spinner::syncTimer() {
  const bool run = m_spinning && !Theme::instance().reduceMotion() && isVisible() && window() != nullptr;
  if (run && !m_timer->isActive()) m_timer->start();
  else if (!run && m_timer->isActive()) m_timer->stop();
}

void Spinner::paint(QPainter* p) {
  if (!p) return;
  const qreal d = std::min(width(), height());
  if (d <= 4.0) return;
  p->setRenderHint(QPainter::Antialiasing, true);

  const qreal inset = m_stroke * 0.5 + 0.5;
  const QRectF arcRect((width() - d) * 0.5 + inset, (height() - d) * 0.5 + inset,
                       d - inset * 2.0, d - inset * 2.0);
  const QColor fg = resolveColor(m_colorRole);

  p->setPen(QPen(alphaBlend(fg, 44), m_stroke, Qt::SolidLine, Qt::RoundCap));
  p->setBrush(Qt::NoBrush);
  p->drawEllipse(arcRect);

  p->setPen(QPen(fg, m_stroke, Qt::SolidLine, Qt::RoundCap));
  const int startAngle16 = static_cast<int>(std::round(-m_angle * 16.0));
  p->drawArc(arcRect, startAngle16, -250 * 16);
}

// Dialogs & Sheets
void showAlertDialog(Window* win, const AlertDialogSpec& spec) {
  if (!win) return;
  auto* card = new FlexItem(FlexDirection::Column);
  card->setBackground(ColorRole::SidebarBg, Tokens::Radius::Window);
  card->setPadding(Tokens::Space::Xl, Tokens::Space::Xl);
  card->setSpacing(Tokens::Space::Md);
  card->setFixedWidth(spec.width);

  if (spec.icon != IconId::None) {
    auto* iconRow = new FlexItem(FlexDirection::Row);
    iconRow->setJustify(FlexJustify::Center);
    auto* badge = new FlexItem(FlexDirection::Row);
    badge->setAlign(FlexAlign::Center);
    badge->setJustify(FlexJustify::Center);
    badge->setFixedWidth(44.0);
    badge->setFixedHeight(44.0);
    badge->setBackground(ColorRole::SurfaceHigh, Tokens::Radius::Pill);
    auto* ic = new Icon();
    ic->setIcon(spec.icon);
    ic->setSize(20.0);
    ic->setColorRole(ColorRole::Accent);
    badge->addChild(ic, 0.0);
    iconRow->addChild(badge, 0.0);
    card->addChild(iconRow, 0.0);
  }

  auto* heading = new Label();
  heading->setText(spec.heading);
  heading->setFontSize(Tokens::Type::Title);
  heading->setFontWeight(QFont::DemiBold);
  heading->setColorRole(ColorRole::Text);
  heading->setTextAlign(TextAlign::Center);
  card->addChild(heading, 0.0);

  if (!spec.body.isEmpty()) {
    auto* body = new Label();
    body->setText(spec.body);
    body->setFontSize(Tokens::Type::BodySm);
    body->setColorRole(ColorRole::TextMuted);
    body->setTextAlign(TextAlign::Center);
    body->setWrap(true);
    body->setMaxLines(6);
    card->addChild(body, 0.0);
  }

  if (spec.extraChild) card->addChild(spec.extraChild, 0.0);

  auto* btnRow = new FlexItem(FlexDirection::Row);
  btnRow->setSpacing(Tokens::Space::Sm);
  const auto onResp = spec.onResponse;
  QPointer<Window> safeWin(win);
  for (const auto& r : spec.responses) {
    auto* btn = new Button();
    btn->setText(r.label);
    btn->setFontSize(Tokens::Type::BodySm);
    btn->setControlHeight(Tokens::ControlSize::Lg);
    btn->setRadius(Tokens::Radius::concentric(Tokens::Radius::Window, Tokens::Space::Md));
    btn->setVariant(r.tone == RowTone::Suggested   ? ButtonVariant::Primary
                  : r.tone == RowTone::Destructive ? ButtonVariant::Danger
                                                   : ButtonVariant::Subtle);
    const QString respId = r.id;
    btn->setOnClick([safeWin, onResp, respId]() {
      if (safeWin) safeWin->hideOverlay();
      if (onResp) onResp(respId);
    });
    btnRow->addChild(btn, 1.0);
  }
  card->addChild(btnRow, 0.0);

  card->relayout(true);
  const qreal cardH = std::max<qreal>(140.0, card->implicitHeight());
  const QPointF pos(std::max<qreal>(16.0, (win->width() - spec.width) * 0.5),
                    std::max<qreal>(32.0, (win->height() - cardH) * 0.44));
  win->showOverlay(card, pos, true);
}

void showAboutDialog(Window* win, const AboutDialogSpec& spec) {
  if (!win) return;
  auto* card = new FlexItem(FlexDirection::Column);
  card->setBackground(ColorRole::SidebarBg, Tokens::Radius::Window);
  card->setPadding(Tokens::Space::Xl, Tokens::Space::Xl);
  card->setSpacing(Tokens::Space::Md);
  card->setFixedWidth(spec.width);

  QPointer<Window> safeWin(win);
  auto* topBar = new FlexItem(FlexDirection::Row);
  topBar->setJustify(FlexJustify::End);
  topBar->addChild(makeWindowControlButton(IconId::X, [safeWin]() { if (safeWin) safeWin->hideOverlay(); }), 0.0);
  card->addChild(topBar, 0.0);

  auto* hero = new FlexItem(FlexDirection::Column);
  hero->setAlign(FlexAlign::Center);
  hero->setSpacing(Tokens::Space::Sm);

  auto* icWrap = new FlexItem(FlexDirection::Row);
  icWrap->setAlign(FlexAlign::Center);
  icWrap->setJustify(FlexJustify::Center);
  icWrap->setFixedWidth(64.0);
  icWrap->setFixedHeight(64.0);
  icWrap->setBackground(ColorRole::AccentSubtle, Tokens::Radius::Window);
  auto* ic = new Icon();
  ic->setIcon(spec.icon);
  ic->setSize(30.0);
  ic->setColorRole(ColorRole::Accent);
  icWrap->addChild(ic, 0.0);
  hero->addChild(icWrap, 0.0);

  auto* nameLbl = new Label();
  nameLbl->setText(spec.applicationName);
  nameLbl->setFontSize(Tokens::Type::Metric);
  nameLbl->setFontWeight(QFont::DemiBold);
  nameLbl->setColorRole(ColorRole::Text);
  hero->addChild(nameLbl, 0.0);

  if (!spec.developerName.isEmpty()) {
    auto* devLbl = new Label();
    devLbl->setText(spec.developerName);
    devLbl->setFontSize(Tokens::Type::BodySm);
    devLbl->setColorRole(ColorRole::TextMuted);
    hero->addChild(devLbl, 0.0);
  }

  if (!spec.version.isEmpty()) {
    auto ver = makeBadge(spec.version, ColorRole::AccentSubtle, ColorRole::Accent, Tokens::Radius::Pill);
    hero->addChild(ver.root, 0.0);
  }

  if (!spec.summary.isEmpty()) {
    auto* sumLbl = new Label();
    sumLbl->setText(spec.summary);
    sumLbl->setFontSize(Tokens::Type::Label);
    sumLbl->setColorRole(ColorRole::TextMuted);
    sumLbl->setTextAlign(TextAlign::Center);
    sumLbl->setWrap(true);
    sumLbl->setMaxLines(3);
    hero->addChild(sumLbl, 0.0);
  }
  card->addChild(hero, 0.0);

  if (!spec.website.isEmpty() || !spec.license.isEmpty() || !spec.credits.isEmpty()) {
    auto* grp = new PreferencesGroup();
    if (!spec.website.isEmpty()) {
      auto* row = new ActionRow();
      row->setIcon(IconId::Globe);
      row->setTitle(QStringLiteral("Website"));
      row->setSubtitle(spec.website);
      row->setShowChevron(true);
      const QString url = spec.website;
      row->setOnActivated([url]() { QDesktopServices::openUrl(QUrl(url)); });
      grp->addRow(row);
    }
    if (!spec.license.isEmpty()) {
      auto* row = new ActionRow();
      row->setIcon(IconId::Shield);
      row->setTitle(QStringLiteral("License"));
      row->setSubtitle(spec.license);
      grp->addRow(row);
    }
    if (!spec.credits.isEmpty()) {
      auto* row = new ActionRow();
      row->setIcon(IconId::Users);
      row->setTitle(QStringLiteral("Credits"));
      row->setSubtitle(spec.credits.join(QStringLiteral(", ")));
      grp->addRow(row);
    }
    card->addChild(grp, 0.0);
  }

  card->relayout(true);
  const qreal cardH = std::max<qreal>(220.0, card->implicitHeight());
  const QPointF pos(std::max<qreal>(16.0, (win->width() - spec.width) * 0.5),
                    std::max<qreal>(24.0, (win->height() - cardH) * 0.45));
  win->showOverlay(card, pos, true);
}

void showBottomSheet(Window* win, const BottomSheetSpec& spec) {
  if (!win) return;
  const bool compact = (win->width() < 560.0);
  const qreal dialogW = std::min<qreal>(spec.maxWidth, std::max<qreal>(280.0, win->width() - 48.0));
  const qreal maxBodyH = std::min<qreal>(spec.maxHeight, std::max<qreal>(220.0, win->height() - (compact ? 96.0 : 120.0)));

  auto* sheet = new FlexItem(FlexDirection::Column);
  sheet->setBackground(ColorRole::SidebarBg, compact ? 0.0 : Tokens::Radius::Window);
  if (compact) {
    sheet->setCornerRadii(Tokens::Radius::WindowCompact, Tokens::Radius::WindowCompact, 0.0, 0.0);
  }
  sheet->setPadding(compact ? Tokens::Space::Md : Tokens::Space::Lg, Tokens::Space::Xl);
  sheet->setSpacing(Tokens::Space::Md);
  sheet->setFixedWidth(dialogW);
  sheet->setClip(true);

  if (compact) {
    auto* handleRow = new FlexItem(FlexDirection::Row);
    handleRow->setJustify(FlexJustify::Center);
    auto* pill = new FlexItem(FlexDirection::Row);
    pill->setFixedWidth(40.0);
    pill->setFixedHeight(4.0);
    pill->setBackground(ColorRole::SurfaceHighest, Tokens::Radius::Pill);
    handleRow->addChild(pill, 0.0);
    sheet->addChild(handleRow, 0.0);
  }

  QPointer<Window> safeWin(win);
  auto* hdr = new FlexItem(FlexDirection::Row);
  hdr->setAlign(FlexAlign::Center);
  hdr->setSpacing(Tokens::Space::Sm);
  auto* ttl = new Label();
  ttl->setText(spec.title);
  ttl->setFontSize(Tokens::Type::Title);
  ttl->setFontWeight(QFont::DemiBold);
  ttl->setColorRole(ColorRole::Text);
  hdr->addChild(ttl, 1.0);
  hdr->addChild(makeWindowControlButton(IconId::X, [safeWin]() { if (safeWin) safeWin->hideOverlay(); }), 0.0);
  sheet->addChild(hdr, 0.0);

  // Measure content first so overflowing dialogs scroll cleanly instead of clipping rows.
  qreal contentH = 0.0;
  if (spec.content) {
    const qreal innerW = std::max<qreal>(200.0, dialogW - Tokens::Space::Xl * 2.0);
    spec.content->setWidth(innerW);
    if (auto* f = qobject_cast<FlexItem*>(spec.content)) f->relayout(true);
    contentH = std::max<qreal>(spec.content->implicitHeight(), spec.content->height());
    if (contentH > maxBodyH) {
      auto* sc = new ScrollView();
      sc->setContentPadding(Tokens::Space::None, Tokens::Space::None);
      sc->setContentSpacing(Tokens::Space::None);
      sc->setImplicitHeight(maxBodyH);
      sc->setHeight(maxBodyH);
      sc->content()->addChild(spec.content, 0.0);
      sheet->addChild(sc, 1.0);
    } else {
      sheet->addChild(spec.content, 0.0);
    }
  }

  sheet->setWidth(dialogW);
  sheet->relayout(true);
  sheet->relayout(true);
  const qreal maxSheetH = std::min<qreal>(win->height() - (compact ? 32.0 : 64.0), maxBodyH + 92.0);
  const qreal sheetH = std::min<qreal>(maxSheetH, std::max<qreal>(140.0, sheet->implicitHeight()));
  sheet->setFixedHeight(sheetH);

  const QPointF pos = compact
      ? QPointF(std::max<qreal>(16.0, (win->width() - dialogW) * 0.5),
                std::max<qreal>(24.0, win->height() - sheetH))
      : QPointF(std::max<qreal>(16.0, (win->width() - dialogW) * 0.5),
                std::max<qreal>(24.0, (win->height() - sheetH) * 0.5));
  win->showOverlay(sheet, pos, true, spec.onDismiss);

  // Desktop modal dialogs use Window::showOverlay's spring + DropShadow directly (no competing tween).
  // Compact bottom sheets override overlay_open with an upward slide from the bottom edge.
  if (compact) {
    detail::stopTaggedAnim(win, "overlay_open");
    QPointer<FlexItem> safeSheet(sheet);
    const qreal targetY = pos.y();
    sheet->setScale(1.0);
    sheet->setY(targetY + 44.0);
    sheet->setOpacity(0.0);
    detail::animateSpring(sheet, "bs_enter", 250, 0.85, 440.0, [safeSheet, targetY](qreal t) {
      if (!safeSheet) return;
      safeSheet->setY(targetY + (1.0 - t) * 44.0);
      safeSheet->setOpacity(std::clamp(t * 1.6, 0.0, 1.0));
    });
  }
}


} // namespace lerp::kit
