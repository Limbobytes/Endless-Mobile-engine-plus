/* GameLoadingPanel.cpp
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

#include "GameLoadingPanel.h"

#include "audio/Audio.h"
#include "Conversation.h"
#include "ConversationPanel.h"
#include "CrashState.h"
#include "DialogPanel.h"
#include "GameData.h"
#include "image/MaskManager.h"
#include "LanguagePacks.h"
#include "Logger.h"
#include "MenuAnimationPanel.h"
#include "MenuPanel.h"
#include "PlayerInfo.h"
#include "Point.h"
#include "image/SpriteSet.h"
#include "shader/StarField.h"
#include "TaskQueue.h"
#include "text/Font.h"
#include "text/FontSet.h"
#include "text/GlyphCacheArchive.h"
#include "UI.h"

#include "opengl.h"

#include <algorithm>
#include <chrono>

using namespace std;

namespace {
	// The wall-clock budget, in milliseconds, for rasterizing glyphs within a
	// single loading frame. The loading circle is all that is drawn while
	// loading, so most of each frame is free; the budget keeps the circle
	// updating smoothly while the glyph cache warms up.
	constexpr int64_t GLYPH_PRELOAD_BUDGET_MS = 15;
}



GameLoadingPanel::GameLoadingPanel(PlayerInfo &player, TaskQueue &queue, const Conversation &conversation,
	UI &gamePanels, bool &finishedLoading)
	: player(player), queue(queue), conversation(conversation), gamePanels(gamePanels),
		finishedLoading(finishedLoading), loadingCircle(140.f, 60)
{
	SetIsFullScreen(true);
}



void GameLoadingPanel::WarmGlyphs()
{
	if(!glyphCorpusBuilt)
	{
		glyphCorpusBuilt = true;
		// A glyph cache that matches the active language pack, the engine,
		// and the font chain skips the rasterizing entirely.
		if(GlyphCacheArchive::TryLoad())
		{
			glyphWarmed = true;
			glyphProgress = 1.;
			return;
		}
		LanguagePacks::CollectCodepoints(glyphCodepoints);
		glyphIt = glyphCodepoints.begin();
		glyphWarmStart = std::chrono::steady_clock::now();
		glyphWarmed = glyphCodepoints.empty();
		if(glyphWarmed)
			return;
	}
	if(glyphWarmed)
		return;

	// Rasterize as many code points as fit in the frame's budget, at both font
	// sizes, so neither the first draw nor the first measurement of a piece of
	// text has to render glyphs on the main thread.
	const auto stepStart = std::chrono::steady_clock::now();
	while(glyphIt != glyphCodepoints.end())
	{
		FontSet::Get(Font::SIZE_14).PreloadGlyph(*glyphIt);
		FontSet::Get(Font::SIZE_18).PreloadGlyph(*glyphIt);
		++glyphIt;
		++glyphsWarmed;

		const int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - stepStart).count();
		if(elapsed >= GLYPH_PRELOAD_BUDGET_MS)
			break;
	}
	glyphProgress = static_cast<double>(glyphsWarmed) / static_cast<double>(glyphCodepoints.size());

	if(glyphIt == glyphCodepoints.end())
	{
		glyphWarmed = true;
		glyphProgress = 1.;

		const int64_t totalMs = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - glyphWarmStart).count();
		string packName;
		if(const LanguagePacks::Pack *pack = LanguagePacks::Active())
			packName = pack->displayName;
		Logger::Log("Warmed the glyph cache for the language pack \"" + packName + "\": "
			+ to_string(glyphsWarmed) + " code points in " + to_string(totalMs) + " ms.",
			Logger::Level::INFO);

		// The pack's glyph state is now complete: save it so the next start
		// with the same pack does not pay the rasterizing cost again. The
		// compression runs in a background task, not this one.
		GlyphCacheArchive::Save(queue);
	}
}



void GameLoadingPanel::Step()
{
	WarmGlyphs();

	// The loading circle tracks the slowest component: data loading or glyph
	// warm-up. With no language pack active, glyphProgress stays 1.
	progress = std::min(GameData::GetProgress(), glyphProgress);

	queue.ProcessSyncTasks();
	if(GameData::IsLoaded() && glyphWarmed)
	{
		// Now that we have finished loading all the basic sprites and sounds, we can look for invalid file paths,
		// e.g. due to capitalization errors or other typos.
		SpriteSet::CheckReferences();
		Audio::CheckReferences();
		// Set the game's initial internal state.
		GameData::FinishLoading();

		player.LoadRecent();

		// All sprites with collision masks should also have their 1x scaled versions, so create
		// any additional scaled masks from the default one.
		GameData::GetMaskManager().ScaleMasks();

		GetUI().Pop(this);
		if(conversation.IsEmpty())
		{
			GetUI().Push(new MenuPanel(player, gamePanels));
			GetUI().Push(new MenuAnimationPanel());
		}
		else
		{
			GetUI().Push(new MenuAnimationPanel());

			auto *talk = new ConversationPanel(player, conversation);

			UI &ui = GetUI();
			talk->SetCallback([&ui](int response) { ui.Quit(); });
			GetUI().Push(talk);
		}
		if (CrashState::HasCrashed())
		{
			GetUI().Push(DialogPanel::Info("Endless Sky crashed during a previously attempted load. "
											 "\"Reduced Graphics\" mode has been turned on, and all "
											 "plugins have been disabled. Please remove or disable any plugins "
											 "you do not need before restarting."));
		}

		finishedLoading = true;
		CrashState::Set(CrashState::LOADED);
	}
}



void GameLoadingPanel::Draw()
{
	glClear(GL_COLOR_BUFFER_BIT);
	GameData::Background().Draw(Point());

	GameData::DrawMenuBackground(this);

	// Draw the loading circle.
	loadingCircle.Draw(Point(), progress);
}
