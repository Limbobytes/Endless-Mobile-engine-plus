/* Font.h
Copyright (c) 2014-2020 by Michael Zahniser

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

#include "../opengl.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

class Color;
class DisplayText;
class Point;



// Class for drawing text with TrueType (and other) font files, rendered
// through SDL_ttf. Each Font holds a chain of fonts in priority order: the
// first font that provides a given glyph is used to render it, so a Latin
// "priority" font can be combined with a CJK-capable "base" font and system
// fonts as a last resort. Glyphs are uploaded to a per-font texture atlas on
// demand and cached for later draws.
//
// The public API matches the previously used bitmap font so that all existing
// draw code is unaffected. Only plain BMP code points (up to U+FFFF) are
// supported, which is the limitation of SDL_ttf's glyph lookup.
class Font {
public:
	// The pixel em size to use for each supported point size, and the height
	// the height in pixels. The heights match the old bitmap font cells so
	// that existing layouts (line spacing, boxes) are unchanged.
	static constexpr int SIZE_14 = 14;
	static constexpr int SIZE_18 = 18;

public:
	Font() noexcept = default;
	// A single font file, or a chain of fonts in priority order (priority
	// font first, base font next, system fonts last).
	Font(const std::vector<std::filesystem::path> &faces, int size);

	void Load(const std::vector<std::filesystem::path> &faces, int size);

	// Draw a text string, subject to the given layout and truncation strategy.
	void Draw(const DisplayText &text, const Point &point, const Color &color) const;
	void DrawAliased(const DisplayText &text, double x, double y, const Color &color) const;
	// Draw the given text string, e.g. post-formatting (or without regard to formatting).
	void Draw(const std::string &str, const Point &point, const Color &color) const;
	void DrawAliased(const std::string &str, double x, double y, const Color &color) const;

	// Determine the string's width, without considering formatting.
	int Width(const std::string &str, char after = ' ') const;
	// Get the width of the text while accounting for the desired layout and truncation strategy.
	int FormattedWidth(const DisplayText &text, char after = ' ') const;

	int Height() const noexcept;

	int Space() const noexcept;

	static void ShowUnderlines(bool show) noexcept;


private:
	// A placed glyph in a font's texture atlas.
	struct Glyph final {
		bool measured = false; // Whether metrics have been loaded.
		bool rendered = false; // Whether the glyph is present in the atlas.
		bool hasInk = false; // Whether the glyph draws anything (it may be invisible, e.g. a space).

		// Metrics, in pixels.
		int minx = 0;
		int maxx = 0;
		int miny = 0;
		int maxy = 0;
		int advance = 0;

		// Atlas placement, in pixels.
		int x = 0;
		int y = 0;
		int w = 0;
		int h = 0;
	};

	// A single loaded font file, with its glyph cache and atlas texture.
	struct FontFace final {
		FontFace() noexcept = default;
		FontFace(FontFace &&other) noexcept;
		FontFace &operator=(FontFace &&other) noexcept;
		FontFace(const FontFace &) = delete;
		FontFace &operator=(const FontFace &) = delete;
		~FontFace();

		std::filesystem::path path;
		void *font = nullptr; // A TTF_Font*, kept opaque to avoid header dependencies.
		GLuint texture = 0;

		std::unordered_map<std::uint32_t, Glyph> glyphs;

		// Atlas bookkeeping: shelf-packing state and the atlas size.
		int atlasWidth = 0;
		int atlasHeight = 0;
		int penX = 0;
		int penY = 0;
		int shelfHeight = 0;

		int ascent = 0;
		int spaceAdvance = 0;
	};

	// Loads the metrics of a glyph (rendering not included).
	const Glyph &MeasureGlyph(FontFace &face, std::uint32_t codepoint) const;
	// Returns a glyph that is present in the face's atlas.
	const Glyph &RenderGlyph(FontFace &face, std::uint32_t codepoint) const;
	// Uploads a glyph to the face's atlas. Returns false if the glyph cannot be rendered.
	bool UploadGlyph(FontFace &face, std::uint32_t codepoint, Glyph &glyph) const;
	// Allocates atlas space for a glyph of the given size, growing the atlas if needed.
	bool ReserveAtlasSlot(FontFace &face, int width, int height, int &outX, int &outY) const;
	// Doubles the face's atlas, clearing and lazily repopulating all cached glyphs.
	void GrowAtlas(FontFace &face) const;

	// Returns the first face that provides the given glyph, or nullptr.
	FontFace *FaceForCodepoint(std::uint32_t codepoint) const;
	// Renders nothing, for a codepoint no face can provide.
	const Glyph &MissingGlyph(std::uint32_t codepoint) const;
	// Substitutes typographic quotes, matching the original bitmap font behavior.
	static std::uint32_t SubstituteCodepoint(std::uint32_t codepoint, bool isAfterSpace) noexcept;

	void SetUpShader() const;
	int WidthRawString(const char *str, char after) const;

	std::string TruncateText(const DisplayText &text, int &width) const;
	std::string TruncateBack(const std::string &str, int &width) const;
	std::string TruncateFront(const std::string &str, int &width) const;
	std::string TruncateMiddle(const std::string &str, int &width) const;

	std::string TruncateEndsOrMiddle(const std::string &str, int &width,
		std::function<std::string(const std::string &, int)> getResultString) const;


private:
	// The faces, in priority order. Faces that failed to load are skipped.
	// Marked mutable because glyph rendering modifies per-face caches.
	mutable std::vector<FontFace> faces;
	std::uint32_t pixelSize = 16;
	int height = 0;
	int space = 0;
	// The baseline offset, in pixels from the top of the line.
	int baseline = 0;

	mutable const Shader *shader = nullptr;
	mutable GLuint currentTexture = 0;
	mutable int screenWidth = 0;
	mutable int screenHeight = 0;
	mutable GLfloat scale[2]{0.f, 0.f};
};