// Reusable LerpKit UI Primitives & Dialog Helpers.
// Uses ONLY the public LerpKit.hpp API (zero Qt private headers!).
#include "lerp/kit/LerpKit.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <memory>

namespace lerp::kit {

// Nautilus-Compatible Smart Filename Extension Offset
int filenameExtensionOffset(const QString& name) {
  const int len = static_cast<int>(name.size());
  if (len <= 1) return len;

  // Find last dot (ignoring leading dot for hidden dotfiles like ".bashrc").
  const int dot = name.lastIndexOf(QLatin1Char('.'));
  if (dot <= 0 || dot >= len - 1) return len;

  // Extensions containing spaces (e.g. "v1.2 notes") aren't real extensions.
  const QString ext = name.mid(dot + 1);
  if (ext.contains(QLatin1Char(' ')) || ext.size() > 12) return len;

  // Compound tar archive extensions (".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2", ".tar.lz", etc.)
  if (dot > 4) {
    const QString prev = name.mid(dot - 4, 4).toLower();
    if (prev == QLatin1String(".tar")) {
      const int tarDot = dot - 4;
      if (tarDot > 0) return tarDot;
    }
  }
  return dot;
}

QString formatWrappedFilename(const QString& name, int fontPx, qreal maxLineWidth,
                              int maxLines, QFont::Weight weight) {
  if (name.isEmpty() || maxLineWidth <= 12.0 || maxLines <= 0) return name;

  QFont f(Theme::instance().fontFamily());
  f.setPixelSize(fontPx);
  f.setWeight(weight);

  const qreal safeW = std::max<qreal>(12.0, maxLineWidth - 2.0);
  QTextLayout layout(name, f);
  QTextOption opt;
  opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
  layout.setTextOption(opt);
  layout.beginLayout();
  while (true) {
    QTextLine line = layout.createLine();
    if (!line.isValid()) break;
    line.setLineWidth(safeW);
  }
  layout.endLayout();

  if (layout.lineCount() <= maxLines) {
    return name;
  }

  QStringList out;
  out.reserve(maxLines);
  for (int i = 0; i < maxLines - 1; ++i) {
    const QTextLine l = layout.lineAt(i);
    out.append(name.mid(l.textStart(), l.textLength()).trimmed());
  }

  const QTextLine tailLine = layout.lineAt(maxLines - 1);
  QString rem = name.mid(tailLine.textStart()).trimmed();

  const QFontMetricsF fm(f);
  if (fm.horizontalAdvance(rem) <= safeW) {
    out.append(rem);
    return out.join(QLatin1Char('\n'));
  }

  // Preserve extension + a few trailing stem chars after `…` when a real extension exists.
  const QString ell = QStringLiteral("…");
  const int extOff = filenameExtensionOffset(rem);
  if (extOff > 0 && extOff < rem.size()) {
    const QString ext = rem.mid(extOff);
    const int keepStem = std::min(4, extOff);
    QString suffix = rem.mid(extOff - keepStem);
    if (fm.horizontalAdvance(ell + suffix) > safeW * 0.65) {
      suffix = ext;
    }
    const qreal suffixW = fm.horizontalAdvance(ell + suffix);
    if (suffixW < safeW * 0.78) {
      const qreal prefixBudget = safeW - suffixW;
      int lo = 0;
      int hi = static_cast<int>(rem.size()) - static_cast<int>(suffix.size());
      while (lo < hi) {
        const int mid = (lo + hi + 1) / 2;
        if (fm.horizontalAdvance(rem.left(mid)) <= prefixBudget) lo = mid;
        else hi = mid - 1;
      }
      out.append(rem.left(lo).trimmed() + ell + suffix);
      return out.join(QLatin1Char('\n'));
    }
  }

  // Folders or extensionless names: clean middle elision strictly fitting safeW.
  out.append(fm.elidedText(rem, Qt::ElideMiddle, safeW));
  return out.join(QLatin1Char('\n'));
}

// Reusable Component Factories
Button* makeIconButton(IconId icon, std::function<void()> onClick, qreal size, qreal iconPx,
                       ButtonVariant variant, bool circular) {
  auto* b = new Button();
  b->setIcon(icon);
  b->setIconSize(iconPx);
  b->setVariant(variant);
  if (circular) {
    b->setCircular(true);
  } else {
    b->setRadius(Tokens::Radius::Md);
  }
  b->setControlHeight(size);
  b->setFixedWidth(size);
  b->setOnClick(std::move(onClick));
  return b;
}

BadgeHandles makeBadge(const QString& text, ColorRole bg, ColorRole fg, qreal radius) {
  auto* pill = new FlexItem(FlexDirection::Row);
  pill->setAlign(FlexAlign::Center);
  pill->setJustify(FlexJustify::Center);
  pill->setPadding(2.0, Tokens::Space::Sm);
  pill->setBackground(bg, radius);

  auto* lbl = new Label();
  lbl->setText(text);
  lbl->setFontSize(Tokens::Type::Caption);
  lbl->setFontWeight(QFont::Medium);
  lbl->setColorRole(fg);
  pill->addChild(lbl, 0.0);
  return BadgeHandles{pill, lbl};
}

FlexItem* makeEmptyState(const EmptyStateSpec& spec) {
  auto* root = new FlexItem(FlexDirection::Column);
  root->setAlign(FlexAlign::Center);
  root->setJustify(FlexJustify::Center);
  root->setSpacing(Tokens::Space::Sm);
  if (spec.framedCard) {
    root->setBackground(ColorRole::Surface, Tokens::Radius::Card);
    root->setPadding(Tokens::Space::Hero, Tokens::Space::Xxl);
  } else {
    root->setPadding(Tokens::Space::Hero, Tokens::Space::Xl);
  }

  auto* iconWrap = new FlexItem(FlexDirection::Row);
  iconWrap->setAlign(FlexAlign::Center);
  iconWrap->setJustify(FlexJustify::Center);
  iconWrap->setFixedWidth(48.0);
  iconWrap->setFixedHeight(48.0);
  iconWrap->setBackground(ColorRole::SurfaceHigh, Tokens::Radius::Pill);
  auto* ic = new Icon();
  ic->setIcon(spec.icon);
  ic->setSize(22.0);
  ic->setColorRole(ColorRole::TextMuted);
  iconWrap->addChild(ic, 0.0);
  root->addChild(iconWrap, 0.0);

  if (!spec.title.isEmpty()) {
    auto* t = new Label();
    t->setText(spec.title);
    t->setFontSize(Tokens::Type::TitleSm);
    t->setFontWeight(QFont::DemiBold);
    t->setColorRole(ColorRole::Text);
    t->setTextAlign(TextAlign::Center);
    root->addChild(t, 0.0);
  }
  if (!spec.subtitle.isEmpty()) {
    auto* s = new Label();
    s->setText(spec.subtitle);
    s->setFontSize(Tokens::Type::Label);
    s->setColorRole(ColorRole::TextMuted);
    s->setTextAlign(TextAlign::Center);
    root->addChild(s, 0.0);
  }
  if (!spec.ctaLabel.isEmpty() && spec.onCta) {
    auto* cta = new Button();
    cta->setText(spec.ctaLabel);
    cta->setVariant(ButtonVariant::Primary);
    cta->setFontSize(Tokens::Type::BodySm);
    cta->setControlHeight(Tokens::ControlSize::Md);
    cta->setRadius(Tokens::Radius::Md);
    cta->setOnClick(spec.onCta);
    root->addChild(cta, 0.0);
  }
  return root;
}

FlexItem* makeWorkspaceSheet(FlexDirection dir, bool sidebarVisible) {
  auto* sheet = new FlexItem(dir);
  sheet->setBackground(ColorRole::WindowBg, 0.0);
  constexpr qreal kSheetR = Tokens::Radius::concentric(Tokens::Radius::Window, Tokens::Space::Sm);
  sheet->setCornerRadii(sidebarVisible ? kSheetR : 0.0, 0.0, 0.0, 0.0);
  sheet->setClip(true);
  return sheet;
}

Button* makeWindowControlButton(IconId icon, std::function<void()> onClick) {
  auto* b = new Button();
  b->setIcon(icon);
  b->setIconSize(14.0);
  b->setVariant(ButtonVariant::Subtle);
  b->setCircular(true);
  b->setControlHeight(Tokens::ControlSize::WindowBtn);
  b->setFixedWidth(Tokens::ControlSize::WindowBtn);
  const auto syncColors = [b]() {
    b->setCustomColors(resolveColor(ColorRole::ChromeButtonBg),
                       resolveColor(ColorRole::ChromeButtonFg));
  };
  syncColors();
  QObject::connect(&Theme::instance(), &Theme::changed, b, syncColors);
  b->setOnClick(std::move(onClick));
  return b;
}

void showInputDialog(Window* win, const InputDialogSpec& spec) {
  if (!win) return;
  auto* card = new FlexItem(FlexDirection::Column);
  card->setBackground(ColorRole::SidebarBg, Tokens::Radius::Window);
  card->setPadding(0.0, 0.0);
  card->setSpacing(0.0);
  card->setFixedWidth(spec.width);

  QPointer<Window> safeWinHdr(win);
  auto* hdr = new FlexItem(FlexDirection::Row);
  hdr->setAlign(FlexAlign::Center);
  hdr->setFixedHeight(44.0);
  hdr->setPadding(0.0, 10.0);
  auto* hdrPadL = new Spacer();
  hdrPadL->setImplicitWidth(6.0);
  hdr->addChild(hdrPadL, 0.0);
  auto* title = new Label();
  title->setText(spec.title);
  title->setFontSize(Tokens::Type::TitleSm);
  title->setFontWeight(QFont::DemiBold);
  hdr->addChild(title, 1.0);
  hdr->addChild(makeWindowControlButton(IconId::X, [safeWinHdr]() {
    if (safeWinHdr) safeWinHdr->hideOverlay();
  }), 0.0);
  card->addChild(hdr, 0.0);

  auto* body = new FlexItem(FlexDirection::Column);
  body->setPadding(0.0, Tokens::Space::Lg);
  body->setSpacing(Tokens::Space::Md);
  card->addChild(body, 0.0);
  auto* botPad = new Spacer();
  botPad->setImplicitHeight(Tokens::Space::Lg);
  card->addChild(botPad, 0.0);

  if (!spec.subtitle.isEmpty()) {
    auto* sub = new Label();
    sub->setText(spec.subtitle);
    sub->setFontSize(Tokens::Type::Label);
    sub->setColorRole(ColorRole::TextMuted);
    sub->setWrap(true);
    body->addChild(sub, 0.0);
  }

  auto* field = new TextField();
  field->setPlaceholder(spec.placeholder);
  field->setPasswordMode(spec.passwordMode);
  field->setText(spec.initialValue);
  field->setControlHeight(Tokens::ControlSize::Lg);
  body->addChild(field, 0.0);

  auto* errLbl = new Label();
  errLbl->setFontSize(Tokens::Type::Caption);
  errLbl->setColorRole(ColorRole::Danger);
  errLbl->setVisibleInLayout(false);
  body->addChild(errLbl, 0.0);

  auto* btnRow = new FlexItem(FlexDirection::Row);
  btnRow->setJustify(FlexJustify::End);
  btnRow->setSpacing(Tokens::Space::Sm);

  auto accepted = std::make_shared<bool>(false);
  QPointer<Window> safeWin(win);
  QPointer<TextField> safeField(field);
  QPointer<Label> safeErr(errLbl);

  auto submit = [safeWin, safeField, safeErr, accepted, validate = spec.validate, onAccept = spec.onAccept]() {
    if (*accepted || !safeField) return;
    const QString val = safeField->text();
    if (validate) {
      const QString err = validate(val);
      if (!err.isEmpty()) {
        if (safeErr) {
          safeErr->setText(err);
          safeErr->setVisibleInLayout(true);
        }
        return;
      }
    }
    *accepted = true;
    if (safeWin) safeWin->hideOverlay();
    if (onAccept) onAccept(val);
  };

  if (spec.validate) {
    field->setOnTextChanged([safeErr](const QString&) {
      if (safeErr && safeErr->isVisible()) safeErr->setVisibleInLayout(false);
    });
  }

  if (spec.toggleStemOnF2 && spec.selectRangeEnd > 0) {
    auto stemSelected = std::make_shared<bool>(true);
    const int stemEnd = spec.selectRangeEnd;
    field->setOnKeyPressed([safeField, stemSelected, stemEnd](int key, Qt::KeyboardModifiers mods) -> bool {
      if (key == Qt::Key_F2 && mods == Qt::NoModifier && safeField) {
        *stemSelected = !*stemSelected;
        if (*stemSelected) {
          safeField->selectRange(0, std::min<int>(stemEnd, static_cast<int>(safeField->text().size())));
        } else {
          safeField->selectAll();
        }
        return true;
      }
      return false;
    });
  }

  auto* cancelBtn = new Button();
  cancelBtn->setText(spec.cancelLabel);
  cancelBtn->setVariant(ButtonVariant::Subtle);
  cancelBtn->setFontSize(Tokens::Type::BodySm);
  cancelBtn->setControlHeight(Tokens::ControlSize::Md);
  cancelBtn->setRadius(Tokens::Radius::concentric(Tokens::Radius::Window, Tokens::Space::Md));
  cancelBtn->setOnClick([safeWin]() {
    if (safeWin) safeWin->hideOverlay();
  });

  auto* okBtn = new Button();
  okBtn->setText(spec.confirmLabel);
  okBtn->setVariant(ButtonVariant::Primary);
  okBtn->setFontSize(Tokens::Type::BodySm);
  okBtn->setControlHeight(Tokens::ControlSize::Md);
  okBtn->setRadius(Tokens::Radius::concentric(Tokens::Radius::Window, Tokens::Space::Md));
  okBtn->setOnClick(submit);

  field->setOnAccepted(submit);
  btnRow->addChild(cancelBtn, 0.0);
  btnRow->addChild(okBtn, 0.0);
  body->addChild(btnRow, 0.0);

  card->relayout(true);
  const qreal cardH = std::max<qreal>(140.0, card->implicitHeight());
  const QPointF pos((win->width() - spec.width) * 0.5, std::max<qreal>(40.0, (win->height() - cardH) * 0.34));
  auto onCancel = spec.onCancel;
  win->showOverlay(card, pos, true, [accepted, onCancel = std::move(onCancel)]() {
    if (!*accepted && onCancel) onCancel();
  });

  field->focusInput();
  if (spec.selectRangeEnd >= 0) {
    field->selectRange(0, std::min<int>(spec.selectRangeEnd, static_cast<int>(spec.initialValue.size())));
  } else if (spec.selectAllOnOpen) {
    field->selectAll();
  }
}

void showConfirmDialog(Window* win, const ConfirmDialogSpec& spec) {
  if (!win) return;
  auto* card = new FlexItem(FlexDirection::Column);
  card->setBackground(ColorRole::SidebarBg, Tokens::Radius::Window);
  card->setPadding(0.0, 0.0);
  card->setSpacing(0.0);
  card->setFixedWidth(spec.width);

  QPointer<Window> safeWinHdr(win);
  auto* hdr = new FlexItem(FlexDirection::Row);
  hdr->setAlign(FlexAlign::Center);
  hdr->setFixedHeight(44.0);
  hdr->setPadding(0.0, 10.0);
  auto* hdrPadL = new Spacer();
  hdrPadL->setImplicitWidth(6.0);
  hdr->addChild(hdrPadL, 0.0);
  auto* title = new Label();
  title->setText(spec.title);
  title->setFontSize(Tokens::Type::TitleSm);
  title->setFontWeight(QFont::DemiBold);
  hdr->addChild(title, 1.0);
  hdr->addChild(makeWindowControlButton(IconId::X, [safeWinHdr]() {
    if (safeWinHdr) safeWinHdr->hideOverlay();
  }), 0.0);
  card->addChild(hdr, 0.0);

  auto* body = new FlexItem(FlexDirection::Column);
  body->setPadding(0.0, Tokens::Space::Lg);
  body->setSpacing(Tokens::Space::Md);
  card->addChild(body, 0.0);
  auto* botPad = new Spacer();
  botPad->setImplicitHeight(Tokens::Space::Lg);
  card->addChild(botPad, 0.0);

  if (!spec.message.isEmpty()) {
    auto* msg = new Label();
    msg->setText(spec.message);
    msg->setFontSize(Tokens::Type::BodySm);
    msg->setColorRole(ColorRole::TextMuted);
    msg->setWrap(true);
    body->addChild(msg, 0.0);
  }

  auto* btnRow = new FlexItem(FlexDirection::Row);
  btnRow->setJustify(FlexJustify::End);
  btnRow->setSpacing(Tokens::Space::Sm);

  auto confirmed = std::make_shared<bool>(false);
  QPointer<Window> safeWin(win);
  constexpr qreal kBtnR = Tokens::Radius::concentric(Tokens::Radius::Window, Tokens::Space::Md);

  auto* cancelBtn = new Button();
  cancelBtn->setText(spec.cancelLabel);
  cancelBtn->setVariant(ButtonVariant::Subtle);
  cancelBtn->setFontSize(Tokens::Type::BodySm);
  cancelBtn->setControlHeight(Tokens::ControlSize::Md);
  cancelBtn->setRadius(kBtnR);
  cancelBtn->setOnClick([safeWin]() {
    if (safeWin) safeWin->hideOverlay();
  });

  auto* okBtn = new Button();
  okBtn->setText(spec.confirmLabel);
  okBtn->setVariant(spec.danger ? ButtonVariant::Danger : ButtonVariant::Primary);
  okBtn->setFontSize(Tokens::Type::BodySm);
  okBtn->setControlHeight(Tokens::ControlSize::Md);
  okBtn->setRadius(kBtnR);
  okBtn->setOnClick([safeWin, confirmed, onConfirm = spec.onConfirm]() {
    if (*confirmed) return;
    *confirmed = true;
    if (safeWin) safeWin->hideOverlay();
    if (onConfirm) onConfirm();
  });

  btnRow->addChild(cancelBtn, 0.0);
  btnRow->addChild(okBtn, 0.0);
  body->addChild(btnRow, 0.0);

  card->relayout(true);
  const qreal cardH = std::max<qreal>(120.0, card->implicitHeight());
  const QPointF pos((win->width() - spec.width) * 0.5, std::max<qreal>(40.0, (win->height() - cardH) * 0.36));
  auto onCancel = spec.onCancel;
  win->showOverlay(card, pos, true, [confirmed, onCancel = std::move(onCancel)]() {
    if (!*confirmed && onCancel) onCancel();
  });
}


} // namespace lerp::kit
