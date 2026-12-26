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

#include "../shader/Shader.h"

#include "../opengl.h"
#include "GlyphCache.h"
#include "TextureAtlas.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

class Color;
class DisplayText;
class Point;



// A font file to load, optionally selecting a face inside a font collection.
struct FontSource {
	std::filesystem::path path;
	int faceIndex = 0;

	FontSource() = default;
	FontSource(std::filesystem::path path, int faceIndex = 0)
		: path(std::move(path)), faceIndex(faceIndex) {}

	bool operator==(const FontSource &other) const
	{
		return faceIndex == other.faceIndex && path == other.path;
	}
};



// Class for drawing text with TrueType (and other) font files, rendered
// through FreeType. Each Font holds a chain of fonts in priority order: the
// first font that provides a given glyph is used to render it, so a Latin
// "priority" font can be combined with a CJK-capable "base" font and system
// fonts as a last resort. Glyphs are uploaded to a shared single-channel
// texture atlas and drawn as one batched buffer of quads per string, with a
// single upload and a single draw call.
//
// The public API matches the previously used bitmap font so that all existing
// draw code is unaffected. Only plain BMP code points (up to U+FFFF) are
// supported, which is the limitation of FreeType's char lookup.
class Font {
public:
	// The supported point sizes.
	static constexpr int SIZE_14 = 14;
	static constexpr int SIZE_18 = 18;

public:
	Font() noexcept = default;

	void Load(const std::vector<FontSource> &faces, int size);

	// A glyph in a serializable form, e.g. for the language pack's glyph
	// cache (see GlyphCacheArchive).
	struct CachedGlyph {
		std::uint32_t codepoint = 0;
		GlyphCache glyph;
	};

	// A copy of the glyph cache: every cached code point with its metrics and
	// atlas placement. Does not touch the GL state.
	std::vector<CachedGlyph> ExportGlyphs() const;
	// Replace the whole glyph cache with the given one. The entries are
	// validated first; if any of them is inconsistent with the atlas, nothing
	// is imported and false is returned.
	bool ImportGlyphs(const std::vector<CachedGlyph> &glyphs);

	// The atlas dimensions, or 0 if the atlas does not exist (yet).
	int AtlasWidth() const noexcept;
	int AtlasHeight() const noexcept;
	// Restore the atlas pixels and the packing cursor that produced them (the
	// glyph import must use the same state). GL-thread only.
	void SetAtlasState(int x, int y, int rowHeight);
	void UploadAtlasRows(int rows, const unsigned char *data);
	std::vector<unsigned char> ReadAtlasRows(int *rows) const;
	// Read back the packing cursor, to save it alongside the atlas pixels.
	void AtlasState(int *x, int *y, int *rowHeight) const;

	// Draw a text string, subject to the given layout and truncation strategy.
	void Draw(const DisplayText &text, const Point &point, const Color &color) const;
	void DrawAliased(const DisplayText &text, double x, double y, const Color &color) const;
	// Draw the given text string, e.g. post-formatting (or without regard to formatting).
	void Draw(const std::string &str, const Point &point, const Color &color) const;
	void DrawAliased(const std::string &str, double x, double y, const Color &color) const;

	// Determine the string's width, without considering formatting.
	int Width(const std::string &str, char after = ' ') const;
	// Determine the width of a substring.
	int Width(const char *str, size_t length, char after = ' ') const;
	// Get the width of the text while accounting for the desired layout and truncation strategy.
	int FormattedWidth(const DisplayText &text, char after = ' ') const;

	// Rasterize and cache the glyph for a code point without drawing it, so
	// the first display of the code point does not pay the rendering cost.
	// Used to warm the glyph cache for a language pack's content while the
	// game loads.
	void PreloadGlyph(std::uint32_t codepoint) const
	{
		GetGlyph(codepoint);
	}

	int Height() const noexcept;

	int Space() const noexcept;

	static void ShowUnderlines(bool show) noexcept;


private:
	// WrappedText draws and measures words from its already-translated buffer
	// through the Raw entry points; going through the public Draw / Width would
	// translate every word a second time.
	friend class WrappedText;

	// A loaded font file: the font data kept alive for the FreeType face, since
	// fonts are read into memory (which also works for Android assets).
	struct FontFace {
		std::filesystem::path path;
		std::vector<unsigned char> data;
		FT_Face face = nullptr;
	};

	// Detect a face whose glyphs render at an extreme size relative to its em
	// and rescale it to compensate, warning about the change. The measured
	// baseline and the correction bounds live with the implementation in
	// Font.cpp.
	void FixExtremeFontSize(FontFace &face, int renderSize);

	// Returns the metrics and atlas placement of a glyph, rendering it on first
	// use. Returns an empty glyph if no font provides the code point.
	const GlyphCache &GetGlyph(std::uint32_t codepoint) const;

	// Renders a glyph from a face and places it in the atlas.
	GlyphCache RenderGlyph(const FontFace &face, std::uint32_t codepoint) const;

	void SetUpShader() const;

	// Draw an already-localized string; the public Draw / DrawAliased entry
	// points run the language-pack translation before calling this.
	void DrawAliasedRaw(const std::string &str, double x, double y, const Color &color) const;

	int WidthRawString(const char *str, char after = ' ') const;
	// Raw measurement of a substring that is not null-terminated (e.g. a word
	// inside WrappedText's already-translated buffer).
	int WidthRawString(const char *str, size_t length, char after = ' ') const;

	std::string TruncateText(const DisplayText &text, int &width) const;
	std::string TruncateBack(const std::string &str, int &width) const;
	std::string TruncateFront(const std::string &str, int &width) const;
	std::string TruncateMiddle(const std::string &str, int &width) const;

	std::string TruncateEndsOrMiddle(const std::string &str, int &width,
		std::function<std::string(const std::string &, int)> getResultString) const;


private:
	// The faces, in priority order.
	std::vector<FontFace> faces;
	// The glyph cache, per code point.
	mutable std::unordered_map<std::uint32_t, GlyphCache> cache;
	// The shared texture atlas: all faces place their glyphs in it, so mixed-
	// font strings need only one texture binding.
	mutable std::unique_ptr<TextureAtlas> atlas;

	// Glyphs are rendered at renderScale times the logical size, for crisper
	// text after bilinear downsampling.
	int renderScale = 2;

	int height = 0;
	int ascender = 0;
	float space = 0.f;

	mutable const Shader *shader = nullptr;
	mutable int screenWidth = 0;
	mutable int screenHeight = 0;
	mutable GLfloat scale[2]{0.f, 0.f};
	mutable bool atlasFullWarned = false;

	// The texture atlas dimensions. A 4096x4096 single-channel atlas holds
	// well over ten thousand glyphs, which covers full CJK coverage with room
	// to spare.
	static constexpr int ATLAS_WIDTH = 4096;
	static constexpr int ATLAS_HEIGHT = 4096;
};