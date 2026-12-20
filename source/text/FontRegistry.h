/* FontRegistry.h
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

#include "Font.h"

#include <filesystem>
#include <string>
#include <vector>



// The engine's font registry: fonts shipped with the engine (listed by
// category in fonts/manifest.txt) plus the fonts the player imported into the
// user fonts folder. Two built-in categories exist: "base" fonts are the
// reliable fallback fonts (wide script coverage), and "priority" fonts are
// tried first for every glyph.
//
// Every font can be turned off, and takes effect after the game is restarted.
// The built-in fonts cannot be deleted (they are part of the engine), while
// the player's own fonts can be. By default, the DroidSansFallback and
// Ubuntu-Regular fonts are enabled. When every font is disabled, only the
// system fonts are used.
class FontRegistry {
public:
	// A font known to the engine, for the font manager.
	struct Font {
		// The name of the font: its file name without extension.
		std::string name;
		// "base" or "priority": whether the font is a fallback font or a font
		// that is tried first for every glyph. Built-in fonts keep the role
		// from the manifest; the player picks the role for imported fonts.
		std::string category;
		// Whether the player imported this font (so its role can be chosen,
		// and it can be deleted).
		bool isUser = false;
	};

	// All known fonts, in display order: built-in fonts (as listed in the
	// manifest), then the player's fonts.
	static std::vector<Font> FontList();

	// The full font chain used for rendering: the enabled priority fonts, the
	// enabled base fonts, the player's enabled fonts, and the system fonts as
	// a last resort. Glyphs are rendered by the first font in the chain that
	// provides them.
	static std::vector<FontSource> BuildFontChain();

	// Import a font file: it is copied into the player's fonts folder, so it
	// keeps working even if the original file is moved or deleted. Returns
	// false if the file could not be copied.
	static bool ImportFont(const std::filesystem::path &file);
	// Import font data (e.g. picked with the Android file chooser) under the
	// given file name: it is stored in the player's fonts folder. Returns false
	// if the name has no font extension or the data could not be written.
	static bool ImportFontData(const std::string &fileName, const std::string &data);

	// Forget the cached font list and states, so that imported fonts become
	// visible without restarting (they still need a restart to be rendered).
	static void Invalidate();
	// Delete the player's font with the given name. Built-in fonts cannot be
	// deleted; this returns false for them.
	static bool DeleteFont(const std::string &name);

	// Whether the font with the given name is enabled.
	static bool IsEnabled(const std::string &name);
	// Turn the font with the given name on or off, persisting the change.
	static void SetEnabled(const std::string &name, bool enabled);

	// Switch a player-imported font between the "priority" and "base" roles.
	// Built-in fonts keep the role from the manifest; this returns false for
	// them.
	static bool SwitchRole(const std::string &name);

	// Whether the registry has changes pending for the next restart: a font
	// turned on or off, a role switched, or a font imported.
	static bool HasChanged();
};