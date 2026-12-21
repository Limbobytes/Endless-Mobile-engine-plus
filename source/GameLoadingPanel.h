/* GameLoadingPanel.h
Copyright (c) 2021 by Michael Zahniser

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include "Panel.h"

#include "LoadingCircle.h"

#include <chrono>
#include <cstdint>
#include <set>

class Conversation;
class PlayerInfo;
class TaskQueue;
class UI;



// Class representing the loading menu, which is shown when loading resources
// (like game data and save files).
class GameLoadingPanel final : public Panel {
public:
	GameLoadingPanel(PlayerInfo &player, TaskQueue &queue, const Conversation &conversation,
		UI &gamePanels, bool &finishedLoading);

	void Step() final;
	void Draw() final;


private:
	// Warm the glyph cache for the active language pack's translated content,
	// a time-budgeted batch per call, so in-game text never rasterizes a new
	// glyph mid-frame. No-op when no pack is active or the cache is warm.
	void WarmGlyphs();

	PlayerInfo &player;
	TaskQueue &queue;
	const Conversation &conversation;
	UI &gamePanels;
	bool &finishedLoading;

	double progress = 0;
	LoadingCircle loadingCircle;

	// The code points of the active pack's translated content to warm, the
	// position within them, and the warm-up state.
	std::set<std::uint32_t> glyphCodepoints;
	std::set<std::uint32_t>::const_iterator glyphIt;
	bool glyphCorpusBuilt = false;
	bool glyphWarmed = true;
	size_t glyphsWarmed = 0;
	double glyphProgress = 1.;
	std::chrono::steady_clock::time_point glyphWarmStart;
};
