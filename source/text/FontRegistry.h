/* FontRegistry.h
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

#include <filesystem>
#include <string>
#include <vector>



// The engine's built-in font registry: fonts shipped with the engine, listed
// by category in fonts/manifest.txt. Two categories exist: "base" fonts are
// the reliable fallback fonts (wide script coverage), and "priority" fonts are
// tried first for every glyph. The player selects one font of each category in
// preferences.txt.
class FontRegistry {
public:
	// The names (file names without extension) of the built-in fonts of the
	// given category, e.g. "base" or "priority".
	static std::vector<std::string> FontNames(const std::string &category);

	// The full font chain used for rendering: the selected priority font, the
	// selected base font, and the system fonts as a last resort. Glyphs are
	// rendered by the first font in the chain that provides them.
	static std::vector<std::filesystem::path> BuildFontChain();
};