/* GameDataPanel.h
Copyright (c) 2026 by the ES-Rework contributors

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. if not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include "ClickZone.h"
#include "Panel.h"
#include "ScrollVar.h"
#include "text/WrappedText.h"

#include <memory>
#include <string>
#include <vector>

class Command;
class Interface;
class RenderBuffer;



// Panel managing the imported game data packages. It lists the packages
// available in the game data directory (plus the engine-only content), lets the
// player activate exactly one of them, delete others, or open the folder for
// manual import, and shows compatibility warnings for packages written for
// newer engines. The active package takes effect after the game is restarted.
//
// The panel reuses the layout and interaction style of the gamerules and
// plugins panels. It lists only the data packages the player imported; the
// engine's own interface data is always loaded underneath them and is not
// shown as a package.
class GameDataPanel : public Panel {
public:
	GameDataPanel();

	virtual void Step() override final;
	virtual void Draw() override final;

	virtual bool KeyDown(SDL_Keycode key, Uint16 mod, const Command &command, bool isNewPress) override final;
	virtual bool Click(int x, int y, MouseButton button, int clicks) override final;
	virtual bool Hover(int x, int y) override final;
	virtual bool Scroll(double dx, double dy) override final;


private:
	// Draw the package list and the description of the selected package.
	void DrawPackages();
	// Render the description of the selected package into the description buffer.
	void RenderDescription();
	// Activate the selected entry, i.e. set the game data package preference.
	void ActivateSelection();
	// Delete the selected data package, falling back to the engine content.
	void DeleteSelection();
	// Open the game data folder in the player's file explorer.
	void OpenFolder() const;
	// Move the selection by the given number of rows.
	void MoveSelection(int offset);
	// Re-clamp the selection after the package list changes.
	void Refresh();


private:
	// The interface and layout of this panel.
	const Interface *ui = nullptr;
	Rectangle listBox;
	Rectangle descriptionBox;

	// The packages: the empty name is the engine-only content row.
	std::string selectedPackage;
	std::string activePackage;
	int selectedIndex = 0;
	bool needsRestart = false;

	// Scrolling state of the list and the description.
	ScrollVar<double> listScroll;
	ScrollVar<double> descriptionScroll;
	std::unique_ptr<RenderBuffer> listClip;
	std::unique_ptr<RenderBuffer> descriptionBuffer;

	// The clickable rows of the package list, for hovering and scrolling.
	std::vector<ClickZone<std::string>> packageZones;
	std::string hoverItem;
};