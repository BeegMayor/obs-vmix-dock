/*
vMix Multiview Dock for OBS Studio
Copyright (C) 2026 Game Evo

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include "multiview-display.hpp"

#include <obs-frontend-api.h>

#include <QScrollBar>
#include <QTimer>
#include <QWidget>

// The dock's content. OBS wraps it in its own QDockWidget (obs_frontend_add_dock_by_id takes a plain QWidget).
class VmixMultiviewDock : public QWidget {
	Q_OBJECT

public:
	static constexpr const char *kDockId = "vmix_multiview_dock";

	explicit VmixMultiviewDock(QWidget *parent = nullptr);

	void handleEvent(obs_frontend_event event);

	QSize sizeHint() const override { return QSize(960, 220); }

private:
	void refreshScenes();
	void updateTally();
	void placeOnFirstRun();
	void toPreview(int index);
	void toProgram(int index);
	void showMenu(int index, const QPoint &globalPos);
	OBSSourceAutoRelease sceneAt(int index) const;

	void loadSettings();
	void saveSettings() const;

	MultiviewDisplay *m_display;
	QScrollBar *m_scroll;
	QTimer m_poll;
	bool m_ready = false; // a scene collection is loaded and OBS is not closing
	int m_divisor = 2;
	bool m_placed = false;
};
