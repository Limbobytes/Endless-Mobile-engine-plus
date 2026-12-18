/* GameDataPanel.h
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

#pragma once

#include "Panel.h"
#include "text/WrappedText.h"

#include <string>



// Panel managing the imported game data packages: it lists the packages
// available in the game data directory, lets the player activate exactly one
// of them, delete others, or open the directory for manual import, and shows
// compatibility warnings for packages written for newer engines.
//
// The active package takes effect after the game is restarted, like plugins.
// This panel draws itself without an interface file, so that the data packages
// (which do not contain UI data) cannot change its layout.
class GameDataPanel : public Panel {
public:
	GameDataPanel();

	virtual void Step() override final;
	virtual void Draw() override final;

	virtual bool KeyDown(SDL_Keycode key, Uint16 mod, const Command &command, bool isNewPress) override final;


private:
	// Refresh the selection state from the game data directory.
	void Refresh();
	// Move the selection by the given number of rows.
	void MoveSelection(int offset);
	// Activate the selected entry, i.e. set the game data package preference.
	void ActivateSelection();
	// Delete the selected data package, falling back to the engine content.
	void DeleteSelection();
	// Open the game data folder in the player's file explorer.
	void OpenGameDataFolder() const;

	void DrawBackdrop() const;
	void DrawButtons() const;

	// Shorten a string so it fits the package list column.
	static std::string Truncate(const std::string &str);


private:
	std::string selectedPackage;
	std::string activePackage;
	int selectedIndex = 0;
	bool needsRestart = false;
	WrappedText aboutText;
};