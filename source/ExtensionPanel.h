/* ExtensionPanel.h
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



// Panel managing the game's "extensions": the imported game data packages, the
// fonts the game renders text with, and the language packs that translate the
// game's text at runtime. It has three tabs:
//
// - Data packages: lists the packages available in the game data directory and
//   lets the player activate exactly one of them, delete others, or open the
//   folder for manual import.
// - Fonts: lists the engine's built-in fonts and the player's own fonts, and
//   lets the player turn them on or off. Built-in fonts cannot be deleted;
//   imported fonts can.
// - Language packs: lists the packs available in the language directory and
//   lets the player activate exactly one of them (translating the game's text)
//   or delete it.
//
// Changes take effect after the game is restarted, like plugins.
//
// A language pack declares the engine and data versions it was written for;
// activating a pack, or a data package, outside those ranges warns the player
// but does not refuse the change.
//
// The panel reuses the layout and interaction style of the gamerules and
// plugins panels, and draws itself without an interface file, so that the data
// packages (which do not contain UI data) cannot change its layout.
class ExtensionPanel : public Panel {
public:
	ExtensionPanel();

	virtual void Step() override final;
	virtual void Draw() override final;

	virtual bool KeyDown(SDL_Keycode key, Uint16 mod, const Command &command, bool isNewPress) override final;
	virtual bool Click(int x, int y, MouseButton button, int clicks) override final;
	virtual bool Hover(int x, int y) override final;
	virtual bool Scroll(double dx, double dy) override final;


private:
	// Draw the current tab.
	void DrawTab();
	// Draw the data package list and description.
	void DrawPackages();
	// Draw the font list and description.
	void DrawFonts();
	// Draw the language pack list and description.
	void DrawLanguages();
	// Re-clamp the selection of the current tab after its list changes.
	void Refresh();
	// Render the description of the selected data package.
	void RenderPackageDescription();
	// Render the description of the selected font.
	void RenderFontDescription();
	// Render the description of the selected language pack.
	void RenderLanguageDescription();
	// Activate the selected data package.
	void ActivatePackage();
	// Delete the selected data package, falling back to the engine content.
	void DeletePackage();
	// Turn the selected font on or off.
	void ToggleFont();
	// Delete the selected font, if the player imported it.
	void DeleteFont();
	// Activate the selected language pack, warning if its engine or data
	// version range does not cover the current engine / data package.
	void ActivateLanguage();
	// Delete the selected language pack.
	void DeleteLanguage();
	// Warn (but do not block) if the active language pack's data version range
	// does not cover the given data package version.
	void WarnIfLanguageDataRangeMismatch(const std::string &dataVersion);
	// Warn (but do not block) if the given language pack does not match the
	// current engine or data package versions.
	void WarnIfLanguageVersionMismatch(const std::string &name);
	// Move the selection of the current tab by the given number of rows.
	void MoveSelection(int offset);


private:
	// The interface and layout of this panel.
	const Interface *ui = nullptr;
	// The active tab: 'd' for data packages, 'f' for fonts, 'l' for language
	// packs.
	char page = 'd';
	bool needsRestart = false;

	// The layout boxes of the current tab, set while drawing.
	Rectangle listBox;
	Rectangle descriptionBox;

	// Selection state of the data package tab.
	std::string selectedPackage;
	std::string activePackage;
	// The committed package when the panel opened; the restart indicator
	// compares against it, so mere selection never looks like a change.
	std::string startupActivePackage;
	int packageIndex = 0;

	// Selection state of the font tab.
	std::string selectedFont;
	int fontIndex = 0;

	// Selection state of the language pack tab.
	std::string selectedLanguage;
	std::string activeLanguage;
	// The committed language pack when the panel opened; the restart indicator
	// compares against it, so mere selection never looks like a change.
	std::string startupActiveLanguage;
	int languageIndex = 0;

	// Scrolling state of the list and the description.
	ScrollVar<double> listScroll;
	ScrollVar<double> descriptionScroll;
	std::unique_ptr<RenderBuffer> listClip;
	std::unique_ptr<RenderBuffer> descriptionBuffer;

	// The clickable rows of the current list, for hovering and scrolling.
	std::vector<ClickZone<std::string>> packageZones;
	std::vector<ClickZone<std::string>> fontZones;
	std::vector<ClickZone<std::string>> languageZones;
	std::string hoverItem;
};