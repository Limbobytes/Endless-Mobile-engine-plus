/* GameDataPanel.cpp
Copyright (c) 2026 by the ES-Rework contributors

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "GameDataPanel.h"

#include "Color.h"
#include "Command.h"
#include "DataPackages.h"
#include "DialogPanel.h"
#include "text/Alignment.h"
#include "text/Font.h"
#include "text/FontSet.h"
#include "Files.h"
#include "GameData.h"
#include "Point.h"
#include "Preferences.h"
#include "Rectangle.h"
#include "Screen.h"
#include "shader/FillShader.h"
#include "shader/StarField.h"
#include "UI.h"

#include "opengl.h"

#include <SDL2/SDL.h>

using namespace std;

namespace {
	// Layout of the panel, in pixels relative to the center of the screen.
	constexpr int LIST_WIDTH = 320;
	constexpr int ROW_HEIGHT = 20;
	constexpr int LIST_TOP = -160;
	constexpr int LIST_BOTTOM = 150;

	// The pseudo-package representing the engine-only content.
	const string ENGINE_CONTENT = "";
}



GameDataPanel::GameDataPanel()
{
	activePackage = Preferences::GameDataPackage();
	selectedPackage = activePackage;
	Refresh();
}



void GameDataPanel::Step()
{
}



void GameDataPanel::Draw()
{
	glClear(GL_COLOR_BUFFER_BIT);
	GameData::Background().Draw(Point());
	DrawBackdrop();

	const Font &font = FontSet::Get(14);
	aboutText.SetFont(font);
	const Color &bright = *GameData::Colors().Get("bright");
	const Color &medium = *GameData::Colors().Get("medium");
	const Color &dim = *GameData::Colors().Get("dim");
	const Color &active = *GameData::Colors().Get("panel background selected");
	const Color warning(1.f, .3f, .3f, 0.f);

	// The package list, on the left.
	const vector<DataPackages::Package> &packages = DataPackages::List();
	const DataPackages::Package *selected = nullptr;

	// The first row is always the engine-only content.
	{
		const bool isSelected = selectedPackage == ENGINE_CONTENT;
		Rectangle row(Point(-LIST_WIDTH, LIST_TOP), Point(-10, LIST_TOP + ROW_HEIGHT));
		if(isSelected)
			FillShader::Fill(row, active);
		AddZone(row, [this]() { selectedPackage = ENGINE_CONTENT; Refresh(); });
		font.Draw("Engine-only content", Point(-LIST_WIDTH + 4, LIST_TOP + 3),
			isSelected ? bright : medium);
		if(activePackage.empty())
			font.Draw("active", Point(-LIST_WIDTH + LIST_WIDTH - 40, LIST_TOP + 3), bright);
	}

	int y = LIST_TOP + ROW_HEIGHT;
	for(const auto &package : packages)
	{
		if(y + ROW_HEIGHT > LIST_BOTTOM)
			break;
		const bool isSelected = selectedPackage == package.name;
		Rectangle row(Point(-LIST_WIDTH, y), Point(-10, y + ROW_HEIGHT));
		if(isSelected)
		{
			FillShader::Fill(row, active);
			selected = &package;
		}
		AddZone(row, [name = package.name, this]() { selectedPackage = name; Refresh(); });

		font.Draw(Truncate(package.displayName), Point(-LIST_WIDTH + 4, y + 3),
			isSelected ? bright : medium);
		if(package.version.empty())
			font.Draw("unknown version", Point(-LIST_WIDTH + LIST_WIDTH - 100, y + 3), dim);
		else if(package.needsNewerEngine)
			font.Draw(package.version + " (newer)", Point(-LIST_WIDTH + LIST_WIDTH - 100, y + 3), warning);
		else
			font.Draw(package.version, Point(-LIST_WIDTH + LIST_WIDTH - 100, y + 3), dim);

		if(package.isActive)
			font.Draw("active", Point(-LIST_WIDTH + LIST_WIDTH - 40, y + 3), bright);

		y += ROW_HEIGHT;
	}

	// The header of the list.
	font.Draw("Imported data packages:", Point(-LIST_WIDTH, LIST_TOP - 25), bright);
	FillShader::Fill(Rectangle(Point(-LIST_WIDTH, LIST_TOP - 7), Point(-10, LIST_TOP - 6)), medium);

	// The details of the selection, on the right.
	const int detailX = -10;
	int detailY = LIST_TOP - 25;
	auto detailLine = [&font, &detailY, &detailX, &bright, &medium, &dim](const string &label,
		const string &value, const Color *color = nullptr)
	{
		font.Draw(label, Point(detailX + 20, detailY), medium);
		font.Draw(Truncate(value), Point(detailX + 130, detailY), color ? *color : bright);
		detailY += 25;
	};

	font.Draw("Game data manager", Point(detailX + 20, detailY), bright);
	detailY += 25;
	FillShader::Fill(Rectangle(Point(detailX + 20, detailY - 7), Point(340, detailY - 6)), medium);
	detailY += 18;

	if(selected)
	{
		detailLine("Name:", selected->displayName);
		detailLine("Version:", selected->version.empty() ? "unknown" : selected->version);

		if(selected->needsNewerEngine)
			detailLine("Compatibility:", "needs a newer engine", &warning);
		else
			detailLine("Compatibility:", "compatible");

		detailLine("Path:", Truncate(selected->path.string()));
		detailLine("Status:", selected->isActive ? "active" : "not active");
	}
	else
	{
		detailLine("Name:", "Engine-only content");
		detailLine("Version:", DataPackages::SupportedDataVersion() + " (engine)");
		detailLine("Compatibility:", "always compatible");
		detailLine("Path:", Truncate(Files::Resources().string()));
		detailLine("Status:", activePackage.empty() ? "active" : "not active");
	}

	// The about text of the selected package.
	detailY += 20;
	if(selected && !selected->about.empty())
	{
		font.Draw("About:", Point(detailX + 20, detailY), bright);
		detailY += 20;
		aboutText.SetWrapWidth(280);
		aboutText.SetAlignment(Alignment::LEFT);
		aboutText.SetText(selected->about);
		aboutText.Wrap();
		aboutText.Draw(Point(detailX + 20, detailY));
	}

	// The import instructions.
	{
		font.Draw("Import:", Point(detailX + 20, LIST_BOTTOM + 40), bright);
		font.Draw("place data package folders or .zip archives in", Point(detailX + 90, LIST_BOTTOM + 40), medium);
		font.Draw("the game data folder, then restart the game.", Point(detailX + 90, LIST_BOTTOM + 58), medium);
		font.Draw("The engine supports game data up to version "
			+ DataPackages::SupportedDataVersion() + ".", Point(detailX + 20, LIST_BOTTOM + 82), medium);
	}

	DrawButtons();

	if(needsRestart)
		font.Draw("The data package changes after the game is restarted.",
			Point(-Screen::Width() / 2, Screen::Height() / 2 - 14), warning);
}



void GameDataPanel::KeyDown(SDL_Keycode key, Uint16 mod, const Command &command, bool isNewPress)
{
	if(key == SDLK_UP)
		MoveSelection(-1);
	else if(key == SDLK_DOWN)
		MoveSelection(1);
	else if(key == SDLK_ESCAPE || key == SDLK_AC_BACK)
		GetUI().Pop();
	else if(key == 'a')
		ActivateSelection();
	else if(key == 'x')
		DeleteSelection();
	else if(key == 'o')
		OpenGameDataFolder();
	else
		return;

	UI::PlaySound(UI::UISound::NORMAL);
}



void GameDataPanel::Refresh()
{
	int count = static_cast<int>(DataPackages::List().size());
	if(selectedIndex > count)
		selectedIndex = count;

	// The selection wraps between the engine content row and the last package.
	if(selectedPackage != ENGINE_CONTENT && !DataPackages::Find(selectedPackage))
		selectedPackage = ENGINE_CONTENT;

	int index = 0;
	bool found = selectedPackage == ENGINE_CONTENT;
	if(!found)
		for(int i = 0; i < count; ++i)
			if(DataPackages::List()[i].name == selectedPackage)
			{
				found = true;
				index = i + 1;
				break;
			}
	if(!found)
	{
		selectedPackage = ENGINE_CONTENT;
		index = 0;
	}
	selectedIndex = index;
	needsRestart = (selectedPackage != activePackage);

	ClearZones();
}



void GameDataPanel::MoveSelection(int offset)
{
	int count = static_cast<int>(DataPackages::List().size());
	int index = selectedIndex + offset;
	if(index < 0)
		index = count;
	else if(index > count)
		index = 0;

	if(index == 0)
		selectedPackage = ENGINE_CONTENT;
	else
		selectedPackage = DataPackages::List()[index - 1].name;

	Refresh();
}



void GameDataPanel::ActivateSelection()
{
	if(selectedPackage == activePackage)
		return;

	activePackage = selectedPackage;
	Preferences::SetGameDataPackage(activePackage);
	Refresh();
}



void GameDataPanel::DeleteSelection()
{
	if(selectedPackage == ENGINE_CONTENT)
		return;

	const DataPackages::Package *package = DataPackages::Find(selectedPackage);
	if(!package)
		return;

	const string name = package->displayName;
	if(package->isActive)
	{
		// Deleting the active package falls back to the engine content.
		Preferences::SetGameDataPackage(string());
		activePackage.clear();
	}

	Files::Delete(package->path);
	selectedPackage = ENGINE_CONTENT;
	Refresh();

	GetUI().Push(DialogPanel::Info("Deleted the game data package \"" + name + "\"."));
}



void GameDataPanel::OpenGameDataFolder() const
{
	Files::OpenGameDataFolder();
}



void GameDataPanel::DrawBackdrop() const
{
	// Dim the game background, like a dialog's backdrop.
	const Rectangle screen(Point(-Screen::Width() / 2, -Screen::Height() / 2),
		Point(Screen::Width() / 2, Screen::Height() / 2));
	FillShader::Fill(screen, Color(0.f, 0.f, 0.f, .5f));
}



void GameDataPanel::DrawButtons() const
{
	const Color &bright = *GameData::Colors().Get("bright");
	const Color &medium = *GameData::Colors().Get("medium");

	const Font &font = FontSet::Get(14);
	// The three action buttons, drawn as text at the bottom of the panel.
	const Point activatePos(-230, LIST_BOTTOM + 30);
	const Point deletePos(-130, LIST_BOTTOM + 30);
	const Point folderPos(20, LIST_BOTTOM + 30);

	font.Draw("_Activate (a)", activatePos, medium);
	font.Draw("_Delete (x)", deletePos, medium);
	font.Draw("_Open folder (o)", folderPos, medium);

	AddZone(Rectangle(activatePos, Point(activatePos.X() + 90, activatePos.Y() + 18)),
		[this]() { ActivateSelection(); });
	AddZone(Rectangle(deletePos, Point(deletePos.X() + 80, deletePos.Y() + 18)),
		[this]() { DeleteSelection(); });
	AddZone(Rectangle(folderPos, Point(folderPos.X() + 100, folderPos.Y() + 18)),
		[this]() { OpenGameDataFolder(); });
}



string GameDataPanel::Truncate(const string &str)
{
	const Font &font = FontSet::Get(14);
	const int maxWidth = LIST_WIDTH - 110;
	if(font.Width(str) <= maxWidth)
		return str;

	string truncated = str;
	while(!truncated.empty() && font.Width(truncated + "...") > maxWidth)
		truncated.pop_back();
	return truncated + "...";
}