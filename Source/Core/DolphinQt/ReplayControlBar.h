// Copyright 2026 Brawlback Team
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QPointer>
#include <QWidget>

class QLabel;
class QTimer;
class ReplayBarButton;

namespace Core
{
class System;
}

// Playback controls floating over the render window while a replay plays. A separate
// window rather than a child widget, so it stays clickable over the native render surface.
class ReplayControlBar final : public QWidget
{
  Q_OBJECT

public:
  explicit ReplayControlBar(Core::System& system);

  void Attach(QWidget* render_widget);
  void Detach();

signals:
  void TogglePauseRequested();

protected:
  bool eventFilter(QObject* object, QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void enterEvent(QEnterEvent* event) override;
  void leaveEvent(QEvent* event) override;

private:
  void Refresh();
  void Reveal();
  void UpdatePlacement();
  void UpdateVisibility();
  bool IsPaused() const;

  Core::System& m_system;
  QPointer<QWidget> m_render_widget;
  QPointer<QWidget> m_render_window;
  QTimer* m_refresh_timer;
  QTimer* m_hide_timer;
  bool m_revealed = false;
  double m_progress = 0.0;

  ReplayBarButton* m_play_pause;
  ReplayBarButton* m_frame_step;
  ReplayBarButton* m_slower;
  ReplayBarButton* m_faster;
  QLabel* m_speed_label;
  QLabel* m_time_label;
  QWidget* m_position_group;
};
