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

#include "multiview-display.hpp"

#include <graphics/vec4.h>

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <objc/objc.h>
#else
#include <obs-nix-platform.h>
#endif

namespace {

// 0xAABBGGRR, the order libobs uses.
constexpr uint32_t kBackground = 0xFF141414;
constexpr uint32_t kIdle = 0xFF3A3A3A;
constexpr uint32_t kIdleHover = 0xFF707070;
constexpr uint32_t kProgram = 0xFF3539E5; // #e53935
constexpr uint32_t kPreview = 0xFF3B8B36; // #368b3b, dark enough for white text
constexpr double kLabelH = 20.0;

uint32_t tallyColor(Tally tally, bool hover)
{
	switch (tally) {
	case Tally::Program:
		return kProgram;
	case Tally::Preview:
		return kPreview;
	case Tally::Idle:
		break;
	}
	return hover ? kIdleHover : kIdle;
}

void fillRect(int x, int y, int w, int h, uint32_t rgba, bool hdr, float white)
{
	if (w <= 0 || h <= 0)
		return;
	vec4 color;
	if (hdr) {
		vec4_from_rgba_srgb(&color, rgba);
		color.x *= white;
		color.y *= white;
		color.z *= white;
	} else {
		vec4_from_rgba(&color, rgba);
	}

	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_effect_set_vec4(gs_effect_get_param_by_name(solid, "color"), &color);
	gs_matrix_push();
	gs_matrix_translate3f(static_cast<float>(x), static_cast<float>(y), 0.0f);
	while (gs_effect_loop(solid, "Solid"))
		gs_draw_sprite(nullptr, 0, static_cast<uint32_t>(w), static_cast<uint32_t>(h));
	gs_matrix_pop();
}

void drawTexture(gs_texture_t *tex, int x, int y, int w, int h, bool hdr, float white)
{
	if (!tex || w <= 0 || h <= 0)
		return;
	gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_eparam_t *image = gs_effect_get_param_by_name(effect, "image");
	if (hdr) {
		gs_effect_set_texture_srgb(image, tex);
		gs_effect_set_float(gs_effect_get_param_by_name(effect, "multiplier"), white);
	} else {
		gs_effect_set_texture(image, tex);
	}
	gs_matrix_push();
	gs_matrix_translate3f(static_cast<float>(x), static_cast<float>(y), 0.0f);
	while (gs_effect_loop(effect, hdr ? "DrawMultiply" : "Draw"))
		gs_draw_sprite(tex, 0, static_cast<uint32_t>(w), static_cast<uint32_t>(h));
	gs_matrix_pop();
}

// Renders the scene at tile size into the tile's own texture.
void renderThumb(SceneTile &tile, uint32_t w, uint32_t h)
{
	OBSSourceAutoRelease source = obs_weak_source_get_source(tile.scene);
	if (!source || obs_source_removed(source))
		return;
	const uint32_t cx = obs_source_get_width(source);
	const uint32_t cy = obs_source_get_height(source);
	if (!cx || !cy)
		return;

	if (!tile.thumb)
		tile.thumb = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_texrender_reset(tile.thumb);
	if (!gs_texrender_begin_with_color_space(tile.thumb, w, h, GS_CS_SRGB))
		return;

	vec4 black;
	vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
	gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
	gs_ortho(0.0f, static_cast<float>(cx), 0.0f, static_cast<float>(cy), -100.0f, 100.0f);
	gs_blend_state_push();
	gs_reset_blend_state();
	obs_source_video_render(source);
	gs_blend_state_pop();
	gs_texrender_end(tile.thumb);

	tile.thumbReady = true;
	tile.thumbW = w;
	tile.thumbH = h;
}

} // namespace

SceneTile::~SceneTile()
{
	if (!thumb && !labelTex)
		return;
	obs_enter_graphics();
	gs_texrender_destroy(thumb);
	gs_texture_destroy(labelTex);
	obs_leave_graphics();
}

MultiviewDisplay::MultiviewDisplay(QWidget *parent) : QWidget(parent)
{
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_NativeWindow);
	setMouseTracking(true);
	setMinimumSize(80, 60);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	hookWindow();
}

MultiviewDisplay::~MultiviewDisplay()
{
	shutdown();
}

void MultiviewDisplay::shutdown()
{
	m_closed = true;
	destroyDisplay();
	setTiles({});
}

// ---- native surface ----------------------------------------------------------------------------------------------

// Docking, floating and tabbing can give the widget a new native window, so the display follows the window, not the
// widget.
void MultiviewDisplay::hookWindow()
{
	QWindow *window = windowHandle();
	if (window == m_window)
		return;
	destroyDisplay();
	if (m_window)
		m_window->removeEventFilter(this);
	m_window = window;
	if (m_window)
		m_window->installEventFilter(this);
}

void MultiviewDisplay::createDisplay()
{
	if (m_closed || m_display || !m_window || !m_window->isExposed() || !isVisible())
		return;

	const double dpr = devicePixelRatioF();
	gs_init_data info = {};
	info.cx = static_cast<uint32_t>(std::max(1, qRound(width() * dpr)));
	info.cy = static_cast<uint32_t>(std::max(1, qRound(height() * dpr)));
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;
#ifdef _WIN32
	info.window.hwnd = reinterpret_cast<HWND>(m_window->winId());
#elif defined(__APPLE__)
	info.window.view = reinterpret_cast<id>(m_window->winId());
#else
	if (obs_get_nix_platform() != OBS_NIX_PLATFORM_X11_EGL)
		return;
	info.window.id = static_cast<uint32_t>(m_window->winId());
	info.window.display = obs_get_nix_platform_display();
#endif

	m_display = obs_display_create(&info, kBackground);
	if (m_display)
		obs_display_add_draw_callback(m_display, drawCallback, this);
}

void MultiviewDisplay::destroyDisplay()
{
	if (!m_display)
		return;
	obs_display_remove_draw_callback(m_display, drawCallback, this);
	obs_display_destroy(m_display);
	m_display = nullptr;
}

void MultiviewDisplay::resizeDisplay()
{
	if (!m_display)
		return;
	const double dpr = devicePixelRatioF();
	obs_display_resize(m_display, static_cast<uint32_t>(std::max(1, qRound(width() * dpr))),
			   static_cast<uint32_t>(std::max(1, qRound(height() * dpr))));
}

bool MultiviewDisplay::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_window) {
		if (event->type() == QEvent::PlatformSurface) {
			auto *surface = static_cast<QPlatformSurfaceEvent *>(event);
			if (surface->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
				destroyDisplay();
		} else if (event->type() == QEvent::Expose) {
			createDisplay();
		}
	}
	return QWidget::eventFilter(watched, event);
}

bool MultiviewDisplay::event(QEvent *event)
{
	switch (event->type()) {
	case QEvent::WinIdChange:
		// The old handle is gone even when Qt keeps the same QWindow object.
		destroyDisplay();
		hookWindow();
		break;
	case QEvent::ToolTip: {
		auto *help = static_cast<QHelpEvent *>(event);
		const int index = tileAt(help->pos());
		if (index >= 0)
			QToolTip::showText(help->globalPos(), m_tiles[static_cast<size_t>(index)]->name, this);
		else
			QToolTip::hideText();
		return true;
	}
	default:
		break;
	}
	return QWidget::event(event);
}

void MultiviewDisplay::paintEvent(QPaintEvent *)
{
	createDisplay();
	// Moving to a monitor with another scale does not always resize the widget.
	if (!qFuzzyCompare(m_dpr, devicePixelRatioF())) {
		resizeDisplay();
		relayout();
	}
}

void MultiviewDisplay::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	createDisplay();
	resizeDisplay();
	relayout();
}

void MultiviewDisplay::moveEvent(QMoveEvent *event)
{
	QWidget::moveEvent(event);
	if (m_display)
		obs_display_update_color_space(m_display);
}

void MultiviewDisplay::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	m_visible = true;
	hookWindow();
	createDisplay();
	resizeDisplay();
	obs_display_set_enabled(m_display, true);
	for (auto &tile : m_tiles)
		setShowing(*tile, true);
	relayout();
}

void MultiviewDisplay::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	// A closed or tabbed-away dock costs nothing: no drawing, and cameras or browsers may go back to sleep.
	m_visible = false;
	obs_display_set_enabled(m_display, false);
	for (auto &tile : m_tiles)
		setShowing(*tile, false);
}

// ---- tiles -------------------------------------------------------------------------------------------------------

// "Showing" is what makes media, browser and camera sources produce frames while they are not on air. It does not make
// them audible: only the program scene is mixed.
void MultiviewDisplay::setShowing(SceneTile &tile, bool showing)
{
	if (tile.showing == showing)
		return;
	OBSSourceAutoRelease source = obs_weak_source_get_source(tile.scene);
	if (source) {
		if (showing)
			obs_source_inc_showing(source);
		else
			obs_source_dec_showing(source);
	}
	tile.showing = showing;
}

void MultiviewDisplay::setTiles(std::vector<std::shared_ptr<SceneTile>> tiles)
{
	// New tiles first, so a source shared by an old and a new scene does not stop in between.
	if (m_visible && !m_closed) {
		for (auto &tile : tiles)
			setShowing(*tile, true);
	}
	for (auto &old : m_tiles) {
		if (std::find(tiles.begin(), tiles.end(), old) == tiles.end())
			setShowing(*old, false);
	}
	m_tiles = std::move(tiles);
	m_hover = -1;
	m_pressed = -1;
	relayout();
}

void MultiviewDisplay::setAspect(double aspect)
{
	if (aspect <= 0.0 || qFuzzyCompare(aspect, m_aspect))
		return;
	m_aspect = aspect;
	relayout();
}

void MultiviewDisplay::setDivisor(int divisor)
{
	m_divisor = std::max(1, divisor);
	publishFrame();
}

void MultiviewDisplay::setScroll(int y)
{
	m_scroll = y;
	publishFrame();
}

void MultiviewDisplay::setScrollBarReserve(int width)
{
	if (m_reserve == width)
		return;
	m_reserve = width;
	relayout();
}

void MultiviewDisplay::relayout()
{
	TileLayoutParams params;
	params.count = static_cast<int>(m_tiles.size());
	params.viewW = width();
	params.viewH = height();
	params.aspect = m_aspect;
	params.labelH = kLabelH;
	params.scrollBarW = m_reserve;
	m_layout = computeTileLayout(params);
	m_dpr = devicePixelRatioF();

	const int maxScroll = std::max(0, static_cast<int>(std::ceil(m_layout.contentH)) - height());
	m_scroll = std::clamp(m_scroll, 0, maxScroll);
	emit scrollRangeChanged(static_cast<int>(std::ceil(m_layout.contentH)), height());

	const int labelW = qRound(m_layout.tileW * m_dpr);
	const int labelH = qRound(kLabelH * m_dpr);
	for (auto &tile : m_tiles)
		tile->label = makeLabel(*tile, labelW, labelH, m_dpr);
	publishFrame();
}

QRectF MultiviewDisplay::tileRect(int index) const
{
	const int col = index % m_layout.cols;
	const int row = index / m_layout.cols;
	const double gap = TileLayoutParams().gap;
	return QRectF(m_layout.offsetX + col * (m_layout.tileW + gap),
		      m_layout.offsetY + row * (m_layout.tileH + gap) - m_scroll, m_layout.tileW, m_layout.tileH);
}

int MultiviewDisplay::tileAt(const QPointF &pos) const
{
	if (m_layout.cols <= 0)
		return -1;
	for (int i = 0; i < static_cast<int>(m_tiles.size()); i++) {
		if (tileRect(i).contains(pos))
			return i;
	}
	return -1;
}

std::shared_ptr<const QImage> MultiviewDisplay::makeLabel(const SceneTile &tile, int width, int height,
							  double dpr) const
{
	if (width <= 0 || height <= 0)
		return nullptr;
	QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
	image.fill(Qt::transparent);

	QFont f = font();
	f.setPixelSize(std::max(1, qRound(12 * dpr)));
	QFont bold = f;
	bold.setBold(true);

	QPainter painter(&image);
	painter.setRenderHint(QPainter::TextAntialiasing);
	painter.setPen(Qt::white);
	const double pad = 6 * dpr;
	const QString number = QString::number(tile.number);
	const double numberW = QFontMetricsF(bold).horizontalAdvance(number);
	painter.setFont(bold);
	painter.drawText(QRectF(pad, 0, numberW + 1, height), Qt::AlignVCenter | Qt::AlignLeft, number);

	const double nameX = pad + numberW + pad;
	const double nameW = width - nameX - pad;
	if (nameW > 0) {
		const QString text = QFontMetricsF(f).elidedText(tile.name, Qt::ElideRight, nameW);
		painter.setFont(f);
		painter.drawText(QRectF(nameX, 0, nameW + 1, height),
				 Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, text);
	}
	painter.end();
	return std::make_shared<const QImage>(std::move(image));
}

void MultiviewDisplay::publishFrame()
{
	auto frame = std::make_shared<MultiviewFrame>();
	const double dpr = m_dpr > 0.0 ? m_dpr : devicePixelRatioF();
	frame->border = std::max(1, qRound(3 * dpr));
	frame->divisor = m_divisor;

	if (m_layout.cols > 0) {
		const int w = qRound(m_layout.tileW * dpr);
		const int labelH = qRound(kLabelH * dpr);
		const int videoH = qRound(m_layout.videoH * dpr);
		for (int i = 0; i < static_cast<int>(m_tiles.size()); i++) {
			const QRectF rect = tileRect(i);
			if (rect.bottom() <= 0 || rect.top() >= height())
				continue; // scrolled out of view: not rendered at all
			const auto &tile = m_tiles[static_cast<size_t>(i)];
			frame->items.push_back({tile, tile->label, tile->tally, i == m_hover, qRound(rect.x() * dpr),
						qRound(rect.y() * dpr), w, videoH, videoH + labelH});
		}
	}

	std::shared_ptr<const MultiviewFrame> published = std::move(frame);
	{
		std::lock_guard<std::mutex> lock(m_frameMutex);
		m_frame.swap(published);
	}
	// The previous frame is released here, outside the lock: it can own the last reference to a tile, and freeing a
	// tile enters the graphics context.
}

// ---- drawing (graphics thread) -----------------------------------------------------------------------------------

void MultiviewDisplay::drawCallback(void *param, uint32_t, uint32_t)
{
	static_cast<MultiviewDisplay *>(param)->draw();
}

void MultiviewDisplay::draw()
{
	std::shared_ptr<const MultiviewFrame> frame;
	{
		std::lock_guard<std::mutex> lock(m_frameMutex);
		frame = m_frame;
	}
	if (!frame)
		return;

	const uint64_t tick = m_tick++;
	const int border = frame->border;

	// Tiles take turns, so half rate means half of the tiles each frame and not all of them every second frame.
	for (size_t i = 0; i < frame->items.size(); i++) {
		const auto &item = frame->items[i];
		SceneTile &tile = *item.tile;
		const int w = item.w - 2 * border;
		const int h = item.videoH - 2 * border;
		if (w <= 0 || h <= 0)
			continue;
		const uint32_t uw = static_cast<uint32_t>(w);
		const uint32_t uh = static_cast<uint32_t>(h);
		const bool due = (tick + i) % static_cast<uint64_t>(frame->divisor) == 0;
		if (due || !tile.thumbReady || tile.thumbW != uw || tile.thumbH != uh)
			renderThumb(tile, uw, uh);

		if (item.label && tile.labelTexFrom != item.label) {
			gs_texture_destroy(tile.labelTex);
			const uint8_t *bits = item.label->constBits();
			tile.labelTex = gs_texture_create(static_cast<uint32_t>(item.label->width()),
							  static_cast<uint32_t>(item.label->height()), GS_RGBA, 1,
							  &bits, 0);
			tile.labelTexFrom = item.label;
		}
	}

	const bool hdr = gs_get_color_space() != GS_CS_SRGB;
	const float white = hdr ? obs_get_video_sdr_white_level() / 80.0f : 1.0f;
	const bool previousSrgb = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(false);
	gs_blend_state_push();

	for (const auto &item : frame->items) {
		SceneTile &tile = *item.tile;
		gs_enable_blending(false);
		fillRect(item.x, item.y, item.w, item.h, tallyColor(item.tally, item.hover), hdr, white);
		const int w = item.w - 2 * border;
		const int h = item.videoH - 2 * border;
		if (tile.thumbReady)
			drawTexture(gs_texrender_get_texture(tile.thumb), item.x + border, item.y + border, w, h, hdr,
				    white);
		else
			fillRect(item.x + border, item.y + border, w, h, 0xFF000000, hdr, white);

		gs_enable_blending(true);
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
		if (tile.labelTex)
			drawTexture(tile.labelTex, item.x, item.y + item.videoH - border / 2,
				    static_cast<int>(gs_texture_get_width(tile.labelTex)),
				    static_cast<int>(gs_texture_get_height(tile.labelTex)), hdr, white);
	}

	gs_blend_state_pop();
	gs_enable_framebuffer_srgb(previousSrgb);
}

// ---- mouse -------------------------------------------------------------------------------------------------------

void MultiviewDisplay::setHover(int index)
{
	if (index == m_hover)
		return;
	m_hover = index;
	setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
	publishFrame();
}

void MultiviewDisplay::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		m_pressed = tileAt(event->position());
}

void MultiviewDisplay::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton)
		return;
	const int pressed = m_pressed;
	m_pressed = -1;
	if (pressed >= 0 && pressed == tileAt(event->position()))
		emit tileClicked(pressed);
}

void MultiviewDisplay::mouseDoubleClickEvent(QMouseEvent *event)
{
	// Qt sends press, release, double click, release. Leaving m_pressed empty keeps that last release from
	// counting as another single click, which would put the scene back into preview.
	m_pressed = -1;
	if (event->button() != Qt::LeftButton)
		return;
	const int index = tileAt(event->position());
	if (index >= 0)
		emit tileDoubleClicked(index);
}

void MultiviewDisplay::mouseMoveEvent(QMouseEvent *event)
{
	setHover(tileAt(event->position()));
}

void MultiviewDisplay::leaveEvent(QEvent *event)
{
	QWidget::leaveEvent(event);
	setHover(-1);
}

void MultiviewDisplay::wheelEvent(QWheelEvent *event)
{
	emit wheelScrolled(event->angleDelta().y());
	event->accept();
}

void MultiviewDisplay::contextMenuEvent(QContextMenuEvent *event)
{
	emit menuRequested(tileAt(event->pos()), event->globalPos());
	event->accept();
}
