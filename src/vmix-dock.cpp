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

#include "vmix-dock.hpp"

#include <obs-module.h>
#include <plugin-support.h>
#include <util/platform.h>
#include <util/util.hpp>

#include <QActionGroup>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMenu>

#include <algorithm>
#include <cstring>

namespace {

// The same per-scene switch as OBS's own "Show in Multiview".
constexpr const char *kShowKey = "show_in_multiview";

bool shownInMultiview(obs_source_t *scene)
{
	OBSDataAutoRelease data = obs_source_get_private_settings(scene);
	obs_data_set_default_bool(data, kShowKey, true);
	return obs_data_get_bool(data, kShowKey);
}

void setShownInMultiview(obs_source_t *scene, bool shown)
{
	OBSDataAutoRelease data = obs_source_get_private_settings(scene);
	obs_data_set_bool(data, kShowKey, shown);
}

std::vector<OBSSource> allScenes()
{
	std::vector<OBSSource> out;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; i++)
		out.emplace_back(list.sources.array[i]);
	obs_frontend_source_list_free(&list);
	return out;
}

// ---- media that keeps playing off air ----
//
// A Media Source stops while it is off air when "Restart playback when source becomes active" is ticked, and that is the
// default, so its tile is black. These helpers flip that one setting for the media inside a scene and put the previous
// values back when it is switched off again.

constexpr const char *kSavedKey = "vmix_dock_saved_playback";

bool isMedia(obs_source_t *source)
{
	const char *id = obs_source_get_unversioned_id(source);
	if (!id)
		return false;
	if (strcmp(id, "vlc_source") == 0)
		return true;
	if (strcmp(id, "ffmpeg_source") != 0)
		return false;
	OBSDataAutoRelease settings = obs_source_get_settings(source);
	return obs_data_get_bool(settings, "is_local_file");
}

std::vector<OBSSource> mediaIn(obs_source_t *scene)
{
	std::vector<OBSSource> out;
	obs_source_enum_full_tree(
		scene,
		[](obs_source_t *, obs_source_t *child, void *param) {
			auto &list = *static_cast<std::vector<OBSSource> *>(param);
			if (isMedia(child) && std::find(list.begin(), list.end(), child) == list.end())
				list.emplace_back(child);
		},
		&out);
	return out;
}

bool playsOffAir(obs_source_t *media)
{
	OBSDataAutoRelease settings = obs_source_get_settings(media);
	if (strcmp(obs_source_get_unversioned_id(media), "vlc_source") == 0)
		return strcmp(obs_data_get_string(settings, "playback_behavior"), "always_play") == 0;
	return !obs_data_get_bool(settings, "restart_on_activate") &&
	       !obs_data_get_bool(settings, "close_when_inactive");
}

void setPlaysOffAir(obs_source_t *media, bool on)
{
	if (playsOffAir(media) == on)
		return;
	const bool vlc = strcmp(obs_source_get_unversioned_id(media), "vlc_source") == 0;
	OBSDataAutoRelease priv = obs_source_get_private_settings(media);
	OBSDataAutoRelease settings = obs_source_get_settings(media);
	OBSDataAutoRelease change = obs_data_create();

	if (on) {
		OBSDataAutoRelease saved = obs_data_create();
		if (vlc) {
			obs_data_set_string(saved, "playback_behavior",
					    obs_data_get_string(settings, "playback_behavior"));
			obs_data_set_string(change, "playback_behavior", "always_play");
		} else {
			for (const char *key : {"restart_on_activate", "close_when_inactive"}) {
				obs_data_set_bool(saved, key, obs_data_get_bool(settings, key));
				obs_data_set_bool(change, key, false);
			}
		}
		obs_data_set_obj(priv, kSavedKey, saved);
	} else {
		OBSDataAutoRelease saved = obs_data_get_obj(priv, kSavedKey);
		if (saved)
			obs_data_apply(change, saved);
		else if (vlc)
			obs_data_set_string(change, "playback_behavior", "stop_restart");
		else
			obs_data_set_bool(change, "restart_on_activate", true);
		obs_data_erase(priv, kSavedKey);
	}
	obs_source_update(media, change);

	// The update alone neither starts nor stops anything. Whatever is on air is left untouched.
	if (obs_source_active(media))
		return;
	if (on)
		obs_source_media_restart(media);
	else
		obs_source_media_stop(media);
}

QString sourceName(obs_source_t *source)
{
	return QString::fromUtf8(obs_source_get_name(source));
}

// Ampersands in scene names are not menu shortcuts.
QString menuText(QString text)
{
	return text.replace('&', "&&");
}

} // namespace

VmixMultiviewDock::VmixMultiviewDock(QWidget *parent) : QWidget(parent)
{
	loadSettings();

	m_display = new MultiviewDisplay(this);
	m_display->setDivisor(m_divisor);
	m_scroll = new QScrollBar(Qt::Vertical, this);
	m_scroll->hide();
	m_display->setScrollBarReserve(m_scroll->sizeHint().width());

	auto *layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(m_display, 1);
	layout->addWidget(m_scroll);

	connect(m_display, &MultiviewDisplay::tileClicked, this, &VmixMultiviewDock::toPreview);
	connect(m_display, &MultiviewDisplay::tileDoubleClicked, this, &VmixMultiviewDock::toProgram);
	connect(m_display, &MultiviewDisplay::menuRequested, this, &VmixMultiviewDock::showMenu);
	connect(m_display, &MultiviewDisplay::wheelScrolled, this,
		[this](int delta) { m_scroll->setValue(m_scroll->value() - delta / 2); });
	connect(m_scroll, &QScrollBar::valueChanged, m_display, &MultiviewDisplay::setScroll);
	// Queued: showing the bar resizes the display, which must not happen inside its own resize.
	connect(
		m_display, &MultiviewDisplay::scrollRangeChanged, this,
		[this](int content, int view) {
			m_scroll->setPageStep(view);
			m_scroll->setSingleStep(24);
			m_scroll->setRange(0, std::max(0, content - view));
			const bool needed = content > view;
			if (needed == m_scroll->isHidden()) {
				m_display->setScrollBarReserve(needed ? 0 : m_scroll->sizeHint().width());
				m_scroll->setVisible(needed);
			}
		},
		Qt::QueuedConnection);

	// Renames, canvas size changes and OBS's own "Show in Multiview" switch have no frontend event.
	m_poll.setInterval(1000);
	connect(&m_poll, &QTimer::timeout, this, [this]() {
		if (m_ready && isVisible())
			refreshScenes();
	});
	m_poll.start();
}

void VmixMultiviewDock::handleEvent(obs_frontend_event event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		m_ready = true;
		placeOnFirstRun();
		refreshScenes();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		m_ready = true;
		refreshScenes();
		break;
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
		refreshScenes();
		break;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_TRANSITION_STOPPED:
		updateTally();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		// Every scene is about to be freed.
		m_ready = false;
		m_display->setTiles({});
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		m_ready = false;
		m_poll.stop();
		m_display->shutdown();
		break;
	default:
		break;
	}
}

void VmixMultiviewDock::refreshScenes()
{
	if (!m_ready)
		return;

	obs_video_info ovi = {};
	if (obs_get_video_info(&ovi) && ovi.base_height)
		m_display->setAspect(static_cast<double>(ovi.base_width) / ovi.base_height);

	const auto &current = m_display->tiles();
	std::vector<std::shared_ptr<SceneTile>> tiles;
	bool renamed = false;

	int number = 0;
	for (const OBSSource &scene : allScenes()) {
		number++; // hidden scenes keep their number, like vMix inputs
		if (!shownInMultiview(scene))
			continue;

		std::shared_ptr<SceneTile> tile;
		for (const auto &existing : current) {
			if (obs_weak_source_references_source(existing->scene, scene)) {
				tile = existing;
				break;
			}
		}
		if (!tile) {
			tile = std::make_shared<SceneTile>();
			tile->scene = OBSGetWeakRef(scene);
		}
		const QString name = sourceName(scene);
		if (tile->name != name || tile->number != number) {
			tile->name = name;
			tile->number = number;
			renamed = true;
		}
		tiles.push_back(std::move(tile));
	}

	if (tiles != current)
		m_display->setTiles(std::move(tiles));
	else if (renamed)
		m_display->relayout();
	updateTally();
}

void VmixMultiviewDock::updateTally()
{
	if (!m_ready)
		return;
	const bool studio = obs_frontend_preview_program_mode_active();
	OBSSourceAutoRelease program = obs_frontend_get_current_scene();
	OBSSourceAutoRelease preview = studio ? obs_frontend_get_current_preview_scene() : nullptr;

	bool changed = false;
	for (const auto &tile : m_display->tiles()) {
		Tally tally = Tally::Idle;
		if (program && obs_weak_source_references_source(tile->scene, program))
			tally = Tally::Program;
		else if (preview && obs_weak_source_references_source(tile->scene, preview))
			tally = Tally::Preview;
		if (tile->tally != tally) {
			tile->tally = tally;
			changed = true;
		}
	}
	if (changed)
		m_display->publishFrame();
}

// OBS adds plugin docks hidden and floating. Once, on the first start, put this one across the bottom. After that OBS
// remembers wherever the user leaves it.
void VmixMultiviewDock::placeOnFirstRun()
{
	if (m_placed)
		return;
	auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	QDockWidget *dock = nullptr;
	for (QWidget *w = parentWidget(); w && !dock; w = w->parentWidget())
		dock = qobject_cast<QDockWidget *>(w);
	if (!mainWindow || !dock)
		return;

	mainWindow->addDockWidget(Qt::BottomDockWidgetArea, dock, Qt::Vertical);
	dock->setFloating(false);
	dock->setVisible(true);
	mainWindow->resizeDocks({dock}, {200}, Qt::Vertical);
	m_placed = true;
	saveSettings();
}

// ---- actions -----------------------------------------------------------------------------------------------------

OBSSourceAutoRelease VmixMultiviewDock::sceneAt(int index) const
{
	const auto &tiles = m_display->tiles();
	if (!m_ready || index < 0 || index >= static_cast<int>(tiles.size()))
		return nullptr;
	return obs_weak_source_get_source(tiles[static_cast<size_t>(index)]->scene);
}

void VmixMultiviewDock::toPreview(int index)
{
	OBSSourceAutoRelease scene = sceneAt(index);
	if (!scene)
		return;
	if (obs_frontend_preview_program_mode_active())
		obs_frontend_set_current_preview_scene(scene);
	else
		obs_frontend_set_current_scene(scene);
}

void VmixMultiviewDock::toProgram(int index)
{
	OBSSourceAutoRelease scene = sceneAt(index);
	if (scene)
		obs_frontend_set_current_scene(scene);
}

void VmixMultiviewDock::showMenu(int index, const QPoint &globalPos)
{
	if (!m_ready)
		return;

	// Actions hold weak references: the scene can disappear while the menu is open.
	auto act = [](OBSWeakSource weak, auto fn) {
		return [weak, fn]() {
			OBSSourceAutoRelease scene = obs_weak_source_get_source(weak);
			if (scene)
				fn(scene.Get());
		};
	};

	QMenu menu(this);
	OBSSourceAutoRelease scene = sceneAt(index);
	if (scene) {
		const OBSWeakSource weak = OBSGetWeakRef(scene);
		menu.addAction(menuText(sourceName(scene)))->setEnabled(false);
		menu.addSeparator();
		if (obs_frontend_preview_program_mode_active())
			menu.addAction(obs_module_text("Menu.ToPreview"), this,
				       act(weak, [](obs_source_t *s) { obs_frontend_set_current_preview_scene(s); }));
		menu.addAction(obs_module_text("Menu.ToProgram"), this,
			       act(weak, [](obs_source_t *s) { obs_frontend_set_current_scene(s); }));

		const std::vector<OBSSource> media = mediaIn(scene);
		if (!media.empty()) {
			const bool on = std::all_of(media.begin(), media.end(),
						    [](const OBSSource &m) { return playsOffAir(m); });
			QAction *play = menu.addAction(obs_module_text("Menu.PlayOffAir"), this,
						       act(weak, [on](obs_source_t *s) {
							       for (const OBSSource &m : mediaIn(s))
								       setPlaysOffAir(m, !on);
						       }));
			play->setCheckable(true);
			play->setChecked(on);
		}
		menu.addAction(obs_module_text("Menu.HideScene"), this, act(weak, [this](obs_source_t *s) {
				       setShownInMultiview(s, false);
				       refreshScenes();
			       }));
		menu.addSeparator();
	}

	QMenu *hidden = menu.addMenu(obs_module_text("Menu.HiddenScenes"));
	std::vector<OBSWeakSource> hiddenScenes;
	for (const OBSSource &s : allScenes()) {
		if (shownInMultiview(s))
			continue;
		const OBSWeakSource weak = OBSGetWeakRef(s);
		hiddenScenes.push_back(weak);
		hidden->addAction(menuText(sourceName(s)), this, act(weak, [this](obs_source_t *h) {
					  setShownInMultiview(h, true);
					  refreshScenes();
				  }));
	}
	hidden->setEnabled(!hiddenScenes.empty());
	if (hiddenScenes.size() > 1) {
		hidden->addSeparator();
		hidden->addAction(obs_module_text("Menu.ShowAll"), this, [this, hiddenScenes]() {
			for (const OBSWeakSource &weak : hiddenScenes) {
				OBSSourceAutoRelease s = obs_weak_source_get_source(weak);
				if (s)
					setShownInMultiview(s, true);
			}
			refreshScenes();
		});
	}

	QMenu *rate = menu.addMenu(obs_module_text("Menu.Rate"));
	auto *group = new QActionGroup(rate);
	const struct {
		const char *text;
		int divisor;
	} rates[] = {{"Menu.Rate.Full", 1}, {"Menu.Rate.Half", 2}, {"Menu.Rate.Quarter", 4}};
	for (const auto &r : rates) {
		const int divisor = r.divisor;
		QAction *action = rate->addAction(obs_module_text(r.text), this, [this, divisor]() {
			m_divisor = divisor;
			m_display->setDivisor(divisor);
			saveSettings();
		});
		action->setCheckable(true);
		action->setChecked(m_divisor == divisor);
		group->addAction(action);
	}

	menu.exec(globalPos);
}

// ---- settings ----------------------------------------------------------------------------------------------------

void VmixMultiviewDock::loadSettings()
{
	BPtr<char> path = obs_module_config_path("settings.json");
	OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path, "bak");
	if (!data)
		return;
	obs_data_set_default_int(data, "frame_divisor", 2);
	m_divisor = std::clamp(static_cast<int>(obs_data_get_int(data, "frame_divisor")), 1, 4);
	m_placed = obs_data_get_bool(data, "placed");
}

void VmixMultiviewDock::saveSettings() const
{
	BPtr<char> dir = obs_module_config_path("");
	os_mkdirs(dir);
	BPtr<char> path = obs_module_config_path("settings.json");
	OBSDataAutoRelease data = obs_data_create();
	obs_data_set_int(data, "frame_divisor", m_divisor);
	obs_data_set_bool(data, "placed", m_placed);
	if (!obs_data_save_json_safe(data, path, "tmp", "bak"))
		obs_log(LOG_WARNING, "could not save settings to %s", path.Get());
}
