// Copyright 2026 Brawlback Team
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/ReplayControlBar.h"

#include <algorithm>

#include <QAbstractButton>
#include <QEnterEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QStringList>
#include <QTimer>
#include <QWindow>

#include "Common/CommonTypes.h"
#include "Core/Core.h"
#include "Core/Rollback/GekkoRollback.h"
#include "Core/Rollback/ReplayControls.h"
#include "Core/System.h"

#include "DolphinQt/Settings.h"

namespace
{
// The launcher's default theme (brawlback-client src/theme/tokens.css).
struct Palette
{
  QColor panel = QColor(QStringLiteral("#0c1918"));
  QColor hover = QColor(QStringLiteral("#142221"));
  QColor rule = QColor(QStringLiteral("#334a47"));
  QColor ink = QColor(QStringLiteral("#eaf5f1"));
  QColor muted = QColor(QStringLiteral("#8a9d9b"));
  QColor accent = QColor(QStringLiteral("#31e4ac"));
  QColor accent_soft = QColor(QStringLiteral("#002f22"));
};
const Palette COLORS;
constexpr int PANEL_ALPHA = 235;

constexpr int PRIMARY_BUTTON_SIZE = 36;
constexpr int BUTTON_SIZE = 30;
constexpr int ICON_SIZE = 12;
constexpr int TEXT_SIZE = 13;
constexpr int SEPARATOR_HEIGHT = 20;
constexpr int PADDING_X = 12;
constexpr int PADDING_Y = 8;
constexpr int ITEM_GAP = 6;
constexpr int GROUP_GAP = 4;
constexpr int PROGRESS_HEIGHT = 2;
constexpr int WINDOW_MARGIN_BOTTOM = 24;
constexpr int WINDOW_MARGIN_SIDE = 16;

constexpr int REFRESH_INTERVAL_MS = 100;
constexpr int HIDE_DELAY_MS = 3000;

QString FormatTime(u64 frames, double frames_per_second)
{
  const u64 seconds =
      frames_per_second > 0.0 ?
          static_cast<u64>(static_cast<double>(frames) / frames_per_second) :
          0;
  return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString FormatSpeed(float speed)
{
  if (speed <= 0.0f)
    return QStringLiteral("∞");
  return QStringLiteral("%1×").arg(QString::number(speed, 'g', 3));
}

QWidget* CreateSeparator()
{
  auto* separator = new QWidget;
  separator->setFixedSize(1, SEPARATOR_HEIGHT);
  separator->setAttribute(Qt::WA_StyledBackground);
  separator->setStyleSheet(QStringLiteral("background: %1;").arg(COLORS.rule.name()));
  return separator;
}

// Fixed to the widest text it can show, so the bar doesn't resize as the text changes.
QLabel* CreateLabel(const QStringList& widest_texts)
{
  auto* label = new QLabel;
  // Style sheets rather than palettes here and in CreateSeparator, since Dolphin's theme
  // overrides palette backgrounds.
  label->setStyleSheet(QStringLiteral("QLabel { background: transparent; border: none; color: %1; "
                                      "font-size: %2px; font-weight: 600; }")
                           .arg(COLORS.accent.name())
                           .arg(TEXT_SIZE));
  label->setAlignment(Qt::AlignCenter);

  label->ensurePolished();
  const QFontMetrics metrics(label->font());
  int width = 0;
  for (const QString& text : widest_texts)
    width = std::max(width, metrics.horizontalAdvance(text));
  label->setFixedWidth(width + 4);
  return label;
}
}  // namespace

class ReplayBarButton final : public QAbstractButton
{
public:
  enum class Icon
  {
    Play,
    Pause,
    FrameStep,
    Slower,
    Faster,
  };

  ReplayBarButton(Icon icon, bool primary, const QString& tooltip)
      : m_icon(icon), m_primary(primary)
  {
    setToolTip(tooltip);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);
    const int size = primary ? PRIMARY_BUTTON_SIZE : BUTTON_SIZE;
    setFixedSize(size, size);
  }

  void SetIcon(Icon icon)
  {
    if (m_icon == icon)
      return;
    m_icon = icon;
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const bool highlighted = underMouse() || isDown();
    const QRectF bounds = QRectF(rect()).adjusted(1, 1, -1, -1);

    QColor icon_color = highlighted ? COLORS.accent : COLORS.ink;
    if (m_primary)
    {
      painter.setPen(QPen(COLORS.accent, 2));
      painter.setBrush(highlighted ? COLORS.accent_soft : Qt::transparent);
      painter.drawRect(bounds.adjusted(1, 1, -1, -1));
      icon_color = COLORS.accent;
    }
    else if (highlighted)
    {
      painter.setPen(Qt::NoPen);
      painter.setBrush(isDown() ? COLORS.accent_soft : COLORS.hover);
      painter.drawRect(bounds);
    }
    if (!isEnabled())
      icon_color = COLORS.muted;

    painter.setPen(Qt::NoPen);
    painter.setBrush(icon_color);
    painter.translate(QRectF(rect()).center() - QPointF(ICON_SIZE, ICON_SIZE) / 2);
    DrawIcon(painter);
  }

private:
  void DrawIcon(QPainter& painter) const
  {
    const auto draw_triangle = [&painter](double left, double right, double inset) {
      QPainterPath path;
      path.moveTo(left, inset);
      path.lineTo(right, ICON_SIZE / 2.0);
      path.lineTo(left, ICON_SIZE - inset);
      path.closeSubpath();
      painter.drawPath(path);
    };

    switch (m_icon)
    {
    case Icon::Play:
      draw_triangle(2.5, 12, 0);
      break;
    case Icon::Pause:
      painter.drawRect(QRectF(1.5, 0, 3.5, 12));
      painter.drawRect(QRectF(7, 0, 3.5, 12));
      break;
    case Icon::FrameStep:
      draw_triangle(0.5, 8.5, 0.5);
      painter.drawRect(QRectF(9.5, 0.5, 2.5, 11));
      break;
    case Icon::Slower:
      painter.drawRect(QRectF(1, 5, 10, 2));
      break;
    case Icon::Faster:
      painter.drawRect(QRectF(1, 5, 10, 2));
      painter.drawRect(QRectF(5, 1, 2, 10));
      break;
    }
  }

  Icon m_icon;
  bool m_primary;
};

ReplayControlBar::ReplayControlBar(Core::System& system) : m_system(system)
{
  setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                 Qt::NoDropShadowWindowHint);
  setAttribute(Qt::WA_TranslucentBackground);
  setAttribute(Qt::WA_ShowWithoutActivating);
  setFocusPolicy(Qt::NoFocus);
  setWindowTitle(tr("Replay Controls"));

  using Icon = ReplayBarButton::Icon;
  m_play_pause = new ReplayBarButton(Icon::Pause, true, tr("Play / Pause"));
  m_frame_step =
      new ReplayBarButton(Icon::FrameStep, false, tr("Frame Advance (pauses first if playing)"));
  m_slower = new ReplayBarButton(Icon::Slower, false, tr("Slower"));
  m_faster = new ReplayBarButton(Icon::Faster, false, tr("Faster"));

  QStringList speed_texts{FormatSpeed(0.0f)};
  for (const float speed : ReplayControls::SpeedSteps())
    speed_texts.append(FormatSpeed(speed));
  m_speed_label = CreateLabel(speed_texts);
  m_speed_label->setToolTip(tr("Playback speed"));
  m_time_label = CreateLabel({QStringLiteral("00:00 / 00:00")});

  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(PADDING_X, PADDING_Y, PADDING_X, PADDING_Y + PROGRESS_HEIGHT);
  layout->setSpacing(ITEM_GAP);
  layout->setSizeConstraint(QLayout::SetFixedSize);
  const auto add_separator = [](QHBoxLayout* to) {
    to->addSpacing(GROUP_GAP);
    to->addWidget(CreateSeparator());
    to->addSpacing(GROUP_GAP);
  };
  layout->addWidget(m_play_pause);
  layout->addWidget(m_frame_step);
  add_separator(layout);
  layout->addWidget(m_slower);
  layout->addWidget(m_speed_label);
  layout->addWidget(m_faster);

  // Only a Netplay Replay has a position to show, so this group hides for the game's own replays.
  m_position_group = new QWidget;
  m_position_group->setObjectName(QStringLiteral("position_group"));
  m_position_group->setStyleSheet(
      QStringLiteral("#position_group { background: transparent; }"));
  auto* position_layout = new QHBoxLayout(m_position_group);
  position_layout->setContentsMargins(0, 0, 0, 0);
  position_layout->setSpacing(ITEM_GAP);
  add_separator(position_layout);
  position_layout->addWidget(m_time_label);
  layout->addWidget(m_position_group);

  const auto step_speed = [this](int direction) {
    ReplayControls::StepSpeed(direction);
    Refresh();
  };
  connect(m_play_pause, &QAbstractButton::clicked, this,
          &ReplayControlBar::TogglePauseRequested);
  connect(m_frame_step, &QAbstractButton::clicked, this,
          [this] { Core::DoFrameStep(m_system); });
  connect(m_slower, &QAbstractButton::clicked, this, [step_speed] { step_speed(-1); });
  connect(m_faster, &QAbstractButton::clicked, this, [step_speed] { step_speed(1); });

  m_refresh_timer = new QTimer(this);
  m_refresh_timer->setInterval(REFRESH_INTERVAL_MS);
  connect(m_refresh_timer, &QTimer::timeout, this, [this] {
    Refresh();
    UpdateVisibility();
  });

  m_hide_timer = new QTimer(this);
  m_hide_timer->setSingleShot(true);
  m_hide_timer->setInterval(HIDE_DELAY_MS);
  connect(m_hide_timer, &QTimer::timeout, this, [this] {
    m_revealed = false;
    UpdateVisibility();
  });

  connect(&Settings::Instance(), &Settings::EmulationStateChanged, this,
          &ReplayControlBar::UpdateVisibility);
}

void ReplayControlBar::Attach(QWidget* render_widget)
{
  Detach();
  if (!render_widget || !ReplayControls::IsReplayPlaying())
    return;

  m_render_widget = render_widget;
  m_render_window = render_widget->window();
  m_render_widget->installEventFilter(this);
  if (m_render_window != m_render_widget)
    m_render_window->installEventFilter(this);

  Reveal();
}

void ReplayControlBar::Detach()
{
  m_refresh_timer->stop();
  m_hide_timer->stop();
  m_revealed = false;
  if (m_render_widget)
    m_render_widget->removeEventFilter(this);
  if (m_render_window)
    m_render_window->removeEventFilter(this);
  m_render_widget = nullptr;
  m_render_window = nullptr;
  hide();
}

bool ReplayControlBar::eventFilter(QObject* object, QEvent* event)
{
  switch (event->type())
  {
  case QEvent::MouseMove:
    if (object == m_render_widget)
      Reveal();
    break;
  case QEvent::Move:
  case QEvent::Resize:
    UpdatePlacement();
    break;
  case QEvent::Show:
  case QEvent::Hide:
  case QEvent::WindowStateChange:
    UpdateVisibility();
    break;
  default:
    break;
  }
  return false;
}

void ReplayControlBar::paintEvent(QPaintEvent*)
{
  QPainter painter(this);

  QColor panel_color = COLORS.panel;
  panel_color.setAlpha(PANEL_ALPHA);
  const QRect panel = rect().adjusted(0, 0, -1, -1);
  painter.setPen(COLORS.rule);
  painter.setBrush(panel_color);
  painter.drawRect(panel);

  if (m_position_group->isHidden())
    return;

  const QRect track(panel.left() + 1, panel.bottom() - PROGRESS_HEIGHT, panel.width() - 1,
                    PROGRESS_HEIGHT);
  painter.fillRect(track, COLORS.rule);
  const int progress_width = static_cast<int>(track.width() * m_progress);
  painter.fillRect(QRect(track.topLeft(), QSize(progress_width, PROGRESS_HEIGHT)), COLORS.accent);
}

void ReplayControlBar::enterEvent(QEnterEvent* event)
{
  m_hide_timer->stop();
  QWidget::enterEvent(event);
}

void ReplayControlBar::leaveEvent(QEvent* event)
{
  if (m_revealed)
    m_hide_timer->start();
  QWidget::leaveEvent(event);
}

bool ReplayControlBar::IsPaused() const
{
  return Core::GetState(m_system) == Core::State::Paused;
}

void ReplayControlBar::Reveal()
{
  m_revealed = true;
  m_hide_timer->start();
  UpdateVisibility();
}

void ReplayControlBar::Refresh()
{
  m_position_group->setVisible(Rollback::IsNetplayReplayPlaying());

  const Rollback::NetplayReplayPlaybackPosition position =
      Rollback::GetNetplayReplayPlaybackPosition();
  m_progress = position.total_frames == 0 ?
                   0.0 :
                   std::clamp(static_cast<double>(position.submitted_frames) /
                                  static_cast<double>(position.total_frames),
                              0.0, 1.0);

  m_play_pause->SetIcon(IsPaused() ? ReplayBarButton::Icon::Play : ReplayBarButton::Icon::Pause);
  m_speed_label->setText(FormatSpeed(ReplayControls::GetSpeed()));
  m_time_label->setText(QStringLiteral("%1 / %2")
                            .arg(FormatTime(position.submitted_frames, position.frames_per_second))
                            .arg(FormatTime(position.total_frames, position.frames_per_second)));
  m_slower->setEnabled(ReplayControls::CanStepSpeed(-1));
  m_faster->setEnabled(ReplayControls::CanStepSpeed(1));
  update();
}

void ReplayControlBar::UpdatePlacement()
{
  if (!m_render_widget || !isVisible())
    return;

  const QPoint origin = m_render_widget->mapToGlobal(QPoint(0, 0));
  const QSize area = m_render_widget->size();
  const QSize bar = sizeHint();
  const int x = origin.x() + std::max(WINDOW_MARGIN_SIDE, (area.width() - bar.width()) / 2);
  const int y = origin.y() + std::max(0, area.height() - bar.height() - WINDOW_MARGIN_BOTTOM);
  move(x, y);
}

void ReplayControlBar::UpdateVisibility()
{
  const bool render_visible = m_render_widget && m_render_widget->isVisible() &&
                              m_render_window && !m_render_window->isMinimized();
  const bool wanted = render_visible && ReplayControls::IsReplayPlaying() &&
                      (m_revealed || IsPaused() || underMouse());
  if (!wanted)
  {
    m_refresh_timer->stop();
    hide();
    return;
  }

  if (!isVisible())
  {
    // Stay above the render window only, not above other applications.
    winId();
    if (QWindow* window = windowHandle(); window && m_render_window->windowHandle())
      window->setTransientParent(m_render_window->windowHandle());
    Refresh();
    show();
    m_refresh_timer->start();
  }
  UpdatePlacement();
}
