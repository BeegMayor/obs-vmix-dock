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

#include "tile-layout.hpp"

#include <obs.hpp>

#include <QImage>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QWidget>
#include <QWindow>

#include <memory>
#include <mutex>
#include <vector>

enum class Tally { Idle, Preview, Program };

// One scene. The first block belongs to the UI thread, the second is only touched inside the graphics context.
struct SceneTile {
	OBSWeakSource scene;
	QString name;
	int number = 0;
	Tally tally = Tally::Idle;
	bool showing = false;
	std::shared_ptr<const QImage> label;

	gs_texrender_t *thumb = nullptr;
	bool thumbReady = false;
	uint32_t thumbW = 0;
	uint32_t thumbH = 0;
	gs_texture_t *labelTex = nullptr;
	std::shared_ptr<const QImage> labelTexFrom;

	SceneTile() = default;
	~SceneTile();
	SceneTile(const SceneTile &) = delete;
	SceneTile &operator=(const SceneTile &) = delete;
};

// What the graphics thread draws. Built by the UI thread, never changed after it is published.
struct MultiviewFrame {
	struct Item {
		std::shared_ptr<SceneTile> tile;
		std::shared_ptr<const QImage> label;
		Tally tally;
		bool hover;
		int x, y, w, videoH, h; // device pixels
	};
	std::vector<Item> items;
	int border = 3;
	int divisor = 2;
};

// Draws every scene tile into ONE native surface. A surface per tile would mean one swap chain and one present per
// scene per frame, which is where similar docks lose their performance.
class MultiviewDisplay : public QWidget {
	Q_OBJECT

public:
	explicit MultiviewDisplay(QWidget *parent = nullptr);
	~MultiviewDisplay() override;

	void setTiles(std::vector<std::shared_ptr<SceneTile>> tiles);
	const std::vector<std::shared_ptr<SceneTile>> &tiles() const { return m_tiles; }

	void setAspect(double aspect);
	void setDivisor(int divisor);
	void setScroll(int y);
	void setScrollBarReserve(int width); // width of the bar while it is hidden, else 0
	void relayout();                     // sizes or names changed
	void publishFrame();                 // only colours or hover changed
	void shutdown();                     // OBS is closing: let go of everything

	QPaintEngine *paintEngine() const override { return nullptr; }

signals:
	void tileClicked(int index);
	void tileDoubleClicked(int index);
	void menuRequested(int index, const QPoint &globalPos);
	void scrollRangeChanged(int contentHeight, int viewHeight);
	void wheelScrolled(int delta);

protected:
	bool event(QEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void moveEvent(QMoveEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void wheelEvent(QWheelEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;

private:
	static void drawCallback(void *param, uint32_t cx, uint32_t cy);
	void draw();

	void hookWindow();
	void createDisplay();
	void destroyDisplay();
	void resizeDisplay();
	void setShowing(SceneTile &tile, bool showing);

	QRectF tileRect(int index) const; // logical pixels, scroll applied
	int tileAt(const QPointF &pos) const;
	void setHover(int index);
	std::shared_ptr<const QImage> makeLabel(const SceneTile &tile, int width, int height, double dpr) const;

	std::vector<std::shared_ptr<SceneTile>> m_tiles;
	TileLayout m_layout;
	double m_aspect = 16.0 / 9.0;
	double m_dpr = 0.0;
	int m_divisor = 2;
	int m_scroll = 0;
	int m_reserve = 0;
	int m_hover = -1;
	int m_pressed = -1;
	bool m_visible = false;
	bool m_closed = false;

	obs_display_t *m_display = nullptr;
	QPointer<QWindow> m_window;

	std::mutex m_frameMutex; // guards m_frame only, never held while calling into OBS
	std::shared_ptr<const MultiviewFrame> m_frame;
	uint64_t m_tick = 0; // graphics thread only
};
