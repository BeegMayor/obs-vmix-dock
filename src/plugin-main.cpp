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

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include <QPointer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

// OBS owns the widget once it is in a dock and deletes it with its main window, before this module is unloaded.
static QPointer<VmixMultiviewDock> dock;

static void onFrontendEvent(enum obs_frontend_event event, void *)
{
	if (dock)
		dock->handleEvent(event);
}

bool obs_module_load(void)
{
	// The dock has to exist now: OBS restores its dock layout right after loading modules, and a dock added later
	// would come up hidden on every start. Scenes are read once OBS says it has finished loading.
	auto *widget = new VmixMultiviewDock();
	if (!obs_frontend_add_dock_by_id(VmixMultiviewDock::kDockId, obs_module_text("Dock.Title"), widget)) {
		delete widget;
		obs_log(LOG_ERROR, "could not add the dock (is the plugin installed twice?)");
		return false;
	}
	dock = widget;
	obs_frontend_add_event_callback(onFrontendEvent, nullptr);
	obs_log(LOG_INFO, "loaded version %s", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
	obs_log(LOG_INFO, "unloaded");
}
