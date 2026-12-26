/* Font.cpp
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

#include "Font.h"

#include "Alignment.h"
#include "../Color.h"
#include "DisplayText.h"
#include "../Files.h"
#include "Format.h"
#include "../GameData.h"
#include "../LanguagePacks.h"
#include "../Logger.h"
#include "../Point.h"
#include "../Preferences.h"
#include "../Screen.h"
#include "Truncate.h"
#include "Utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace std;

namespace {
	bool showUnderlines = false;
	// Offset of a doubled underline, in logical pixels.
	const float UNDERLINE_OFFSET = 2.f;

	// Measured baseline for a "normal" text size: in well-designed fonts the
	// outline height of a lowercase "n" is about 0.53 em (Ubuntu 0.531, Droid
	// Sans Fallback 0.547, WenQuanYi Micro Hei 0.546, Google Sans 0.526).
	// Fonts far outside this band render text at an extreme visual size: a
	// decorative font was measured at 0.28 em (text at nearly half the normal
	// size) and a script font at 0.84 em with 1.5 em advances (oversized,
	// overlapping text). The band leaves room for legitimately small
	// x-heights (a monospace system font measures 0.38 em and passes). Such
	// faces get their pixel size rescaled by REF_GLYPH_RATIO / measured ratio,
	// with the factor clamped so a pathological font can neither vanish nor
	// blow up the glyph atlas.
	constexpr double REF_GLYPH_RATIO = 0.53;
	constexpr double MIN_GLYPH_RATIO = 0.35;
	constexpr double MAX_GLYPH_RATIO = 0.70;
	constexpr double MIN_FIX_FACTOR = 0.5;
	constexpr double MAX_FIX_FACTOR = 2.5;

	FT_Library ftLibrary = nullptr;

	// The font shader's uniform locations, cached after the first setup.
	GLint scaleUniform = -1;
	GLint colorUniform = -1;

	void InitFreeType()
	{
		if(!ftLibrary)
			FT_Init_FreeType(&ftLibrary);
	}

	// Decode the next UTF-8 code point of a NUL-terminated string, advancing
	// 'it'. Invalid bytes are consumed one at a time.
	uint32_t DecodeNextUtf8(const char *&it)
	{
		const unsigned char c = static_cast<unsigned char>(*it);
		int length = 1;
		if(c >= 0xF0)
			length = 4;
		else if(c >= 0xE0)
			length = 3;
		else if(c >= 0xC0)
			length = 2;

		// Clamp the sequence to the remaining string.
		for(int i = 1; i < length; ++i)
			if(!it[i])
			{
				length = i;
				break;
			}

		uint32_t codepoint = c;
		if(length == 2)
			codepoint = ((c & 0x1F) << 6) | (static_cast<unsigned char>(it[1]) & 0x3F);
		else if(length == 3)
			codepoint = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(it[1]) & 0x3F) << 6)
				| (static_cast<unsigned char>(it[2]) & 0x3F);
		else if(length == 4)
			codepoint = ((c & 0x07) << 18) | ((static_cast<unsigned char>(it[1]) & 0x3F) << 12)
				| ((static_cast<unsigned char>(it[2]) & 0x3F) << 6)
				| (static_cast<unsigned char>(it[3]) & 0x3F);

		it += length;
		return codepoint;
	}

	// Byte length of the prefix of 'str' covering its first 'count' code points.
	size_t PrefixBytes(const string &str, size_t count)
	{
		size_t pos = 0;
		for(size_t i = 0; i < count && pos < str.size(); ++i)
		{
			size_t next = Utf8::NextCodePoint(str, pos);
			if(next == string::npos)
				return str.size();
			pos = next;
		}
		return pos;
	}

	// Offset where the suffix of 'str' covering its last 'count' code points begins.
	size_t SuffixStartOffset(const string &str, size_t count)
	{
		size_t pos = str.size();
		for(size_t i = 0; i < count && pos > 0; ++i)
			pos = Utf8::CodePointStart(str, pos - 1);
		return pos;
	}

	string TruncateMiddleCodepoints(const string &str, size_t count)
	{
		size_t head = (count + 1) / 2;
		size_t tail = count / 2;
		return str.substr(0, PrefixBytes(str, head)) + "..." + str.substr(SuffixStartOffset(str, tail));
	}
}



void Font::Load(const vector<FontSource> &faces, int size)
{
	InitFreeType();
	cache.clear();
	atlasFullWarned = false;

	// Glyphs are rendered at renderScale times the logical size, for crisper
	// text after bilinear downsampling.
	renderScale = 2;
	const int renderSize = size * renderScale;

	if(!atlas)
		atlas.reset(new TextureAtlas(ATLAS_WIDTH, ATLAS_HEIGHT));

	// Reserve space up front: the FreeType faces reference the font data of
	// their FontFace entry, so the entries must never be moved.
	this->faces.reserve(faces.size());

	for(const auto &source : faces)
	{
		// Fonts are read into memory, which also loads them through Android's
		// asset system when they are packaged with the engine.
		string data = Files::Read(source.path);
		if(data.empty())
			continue;

		this->faces.emplace_back();
		FontFace &face = this->faces.back();
		face.path = source.path;
		face.data.assign(data.begin(), data.end());

		if(FT_New_Memory_Face(ftLibrary, face.data.data(),
			static_cast<FT_Long>(face.data.size()), source.faceIndex, &face.face))
		{
			Logger::Log("Unable to load font \"" + source.path.string() + "\".", Logger::Level::WARNING);
			face.face = nullptr;
		}
		else
		{
			FT_Set_Pixel_Sizes(face.face, 0, renderSize);
			FixExtremeFontSize(face, renderSize);
		}
	}

	if(!this->faces.empty())
	{
		// Extract the metrics from the primary font.
		const FT_Face primary = this->faces.front().face;
		height = static_cast<int>((primary->size->metrics.height >> 6) / renderScale);
		ascender = static_cast<int>((primary->size->metrics.ascender >> 6) / renderScale);

		// Measure the width of a space.
		const FT_UInt spaceIndex = FT_Get_Char_Index(primary, ' ');
		if(spaceIndex && !FT_Load_Glyph(primary, spaceIndex, FT_LOAD_RENDER))
			space = (primary->glyph->advance.x >> 6) / static_cast<float>(renderScale);
	}

	if(!this->faces.empty())
	{
		// Log the font chain, so that it is visible which fonts are used.
		string chain;
		for(const auto &face : this->faces)
			chain += (chain.empty() ? "" : ", ") + face.path.filename().string();
		Logger::Log("Text font chain (" + to_string(size) + "px): " + chain, Logger::Level::INFO);
	}

	SetUpShader();
}



void Font::FixExtremeFontSize(FontFace &faceEntry, int renderSize)
{
	FT_Face face = faceEntry.face;
	if(!face)
		return;

	// Probe with a lowercase "n": essentially every font, including the CJK
	// fallback faces, carries Latin glyphs. A face without one is left alone
	// rather than guessed at from a different reference character.
	FT_UInt index = FT_Get_Char_Index(face, 'n');
	if(!index)
		return;
	if(FT_Load_Glyph(face, index, FT_LOAD_DEFAULT))
		return;

	// The glyph's height in rendered pixels, as a fraction of the em size.
	double ratio = face->glyph->metrics.height / 64.0 / renderSize;
	if(ratio >= MIN_GLYPH_RATIO && ratio <= MAX_GLYPH_RATIO)
		return;

	double factor = clamp(REF_GLYPH_RATIO / ratio, MIN_FIX_FACTOR, MAX_FIX_FACTOR);
	int newSize = max(1, static_cast<int>(lround(renderSize * factor)));
	FT_Set_Pixel_Sizes(face, 0, newSize);

	Logger::Log("Font \"" + faceEntry.path.filename().string()
		+ "\" renders text at an extreme size (\"n\" height "
		+ Format::Number(ratio, 2) + " em, expected about "
		+ Format::Number(REF_GLYPH_RATIO, 2) + " em); scaled it "
		+ Format::Number(factor, 2) + "x to compensate.",
		Logger::Level::WARNING);
}



const GlyphCache &Font::GetGlyph(uint32_t codepoint) const
{
	static const GlyphCache empty;

	// Code points outside the BMP are not supported by FreeType's char lookup.
	if(codepoint > 0xFFFF)
		return empty;

	auto it = cache.find(codepoint);
	if(it != cache.end())
		return it->second;

	// Try each face in the font stack.
	for(const auto &faceEntry : faces)
	{
		if(!faceEntry.face)
			continue;

		FT_UInt glyphIndex = FT_Get_Char_Index(faceEntry.face, codepoint);
		if(!glyphIndex)
			continue;

		if(FT_Load_Glyph(faceEntry.face, glyphIndex, FT_LOAD_RENDER))
			continue;

		GlyphCache glyph = RenderGlyph(faceEntry, codepoint);
		return cache.emplace(codepoint, move(glyph)).first->second;
	}

	return empty;
}



GlyphCache Font::RenderGlyph(const FontFace &face, uint32_t codepoint) const
{
	GlyphCache glyph;
	FT_GlyphSlot slot = face.face->glyph;
	if(!slot)
		return glyph;

	glyph.advance = (slot->advance.x >> 6) / static_cast<float>(renderScale);
	glyph.bearingX = slot->bitmap_left / static_cast<float>(renderScale);
	glyph.bearingY = slot->bitmap_top / static_cast<float>(renderScale);
	glyph.width = static_cast<float>(slot->bitmap.width) / renderScale;
	glyph.height = static_cast<float>(slot->bitmap.rows) / renderScale;
	glyph.bitmapW = slot->bitmap.width;
	glyph.bitmapH = slot->bitmap.rows;
	glyph.isWhitespace = (slot->bitmap.width == 0 || slot->bitmap.rows == 0);

	if(!glyph.isWhitespace && atlas)
	{
		int x = 0;
		int y = 0;
		if(atlas->Allocate(glyph.bitmapW, glyph.bitmapH, &x, &y))
		{
			atlas->Upload(x, y, glyph.bitmapW, glyph.bitmapH, slot->bitmap.pitch,
				slot->bitmap.buffer);

			glyph.uvRect[0] = static_cast<float>(x) / atlas->Width();
			glyph.uvRect[1] = static_cast<float>(y) / atlas->Height();
			glyph.uvRect[2] = static_cast<float>(x + glyph.bitmapW) / atlas->Width();
			glyph.uvRect[3] = static_cast<float>(y + glyph.bitmapH) / atlas->Height();
			glyph.placed = true;
		}
		else if(!atlasFullWarned)
		{
			atlasFullWarned = true;
			Logger::Log("The font texture atlas is full. Some glyphs will not be drawn.",
				Logger::Level::WARNING);
		}
	}

	return glyph;
}



vector<Font::CachedGlyph> Font::ExportGlyphs() const
{
	vector<CachedGlyph> glyphs;
	glyphs.reserve(cache.size());
	for(const auto &it : cache)
		glyphs.push_back(CachedGlyph{it.first, it.second});
	return glyphs;
}



bool Font::ImportGlyphs(const vector<CachedGlyph> &glyphs)
{
	// Placed glyphs must describe a bitmap that lies in the atlas; the rest
	// must carry no atlas placement at all.
	const float atlasW = atlas ? static_cast<float>(atlas->Width()) : 0.f;
	const float atlasH = atlas ? static_cast<float>(atlas->Height()) : 0.f;
	if(!atlas)
		return false;

	for(const CachedGlyph &cached : glyphs)
	{
		if(cached.codepoint > 0xFFFF)
			return false;
		const GlyphCache &glyph = cached.glyph;
		if(!isfinite(glyph.advance))
			return false;
		if(!glyph.placed)
		{
			// Whitespace and glyphs dropped for a full atlas never entered it.
			if(glyph.uvRect[0] || glyph.uvRect[1] || glyph.uvRect[2] || glyph.uvRect[3])
				return false;
			continue;
		}
		if(glyph.isWhitespace || glyph.bitmapW <= 0 || glyph.bitmapH <= 0)
			return false;
		if(glyph.uvRect[0] < 0.f || glyph.uvRect[1] < 0.f
			|| glyph.uvRect[2] > 1.f || glyph.uvRect[3] > 1.f
			|| glyph.uvRect[2] <= glyph.uvRect[0] || glyph.uvRect[3] <= glyph.uvRect[1])
			return false;
		// The rectangle must match the recorded bitmap size exactly, so the
		// restored atlas image lines up with the restored coordinates.
		const float w = (glyph.uvRect[2] - glyph.uvRect[0]) * atlasW;
		const float h = (glyph.uvRect[3] - glyph.uvRect[1]) * atlasH;
		if(abs(w - static_cast<float>(glyph.bitmapW)) > 0.01f
			|| abs(h - static_cast<float>(glyph.bitmapH)) > 0.01f)
			return false;
	}

	cache.clear();
	for(const CachedGlyph &cached : glyphs)
		cache.emplace(cached.codepoint, cached.glyph);
	return true;
}



int Font::AtlasWidth() const noexcept
{
	return atlas ? atlas->Width() : 0;
}



int Font::AtlasHeight() const noexcept
{
	return atlas ? atlas->Height() : 0;
}



void Font::SetAtlasState(int x, int y, int rowHeight)
{
	if(atlas)
		atlas->SetState(x, y, rowHeight);
}



void Font::AtlasState(int *x, int *y, int *rowHeight) const
{
	if(!atlas)
	{
		if(x)
			*x = 0;
		if(y)
			*y = 0;
		if(rowHeight)
			*rowHeight = 0;
		return;
	}
	atlas->GetState(x, y, rowHeight);
}



void Font::UploadAtlasRows(int rows, const unsigned char *data)
{
	if(atlas)
		atlas->UploadRows(rows, data);
}



vector<unsigned char> Font::ReadAtlasRows(int *rows) const
{
	if(!atlas)
	{
		if(rows)
			*rows = 0;
		return {};
	}
	return atlas->ReadUsedRows(rows);
}



void Font::SetUpShader() const
{
	shader = GameData::Shaders().Get("font");

	// Initialize the shared program uniforms only once.
	static bool initialized = false;
	if(!initialized)
	{
		initialized = true;

		scaleUniform = shader->Uniform("scale");
		colorUniform = shader->Uniform("color");

		glUseProgram(shader->Object());
		glUniform1i(shader->Uniform("tex"), 0);
		glUseProgram(0);
	}

	// We must update the screen size next time we draw.
	screenWidth = 0;
	screenHeight = 0;
}



void Font::Draw(const DisplayText &text, const Point &point, const Color &color) const
{
	DrawAliased(text, round(point.X()), round(point.Y()), color);
}



void Font::DrawAliased(const DisplayText &text, double x, double y, const Color &color) const
{
	// Translate before measuring and truncating, so the layout matches the text
	// that is drawn. This is the display-only language hook: the stored string
	// is never modified.
	const DisplayText localized(LanguagePacks::Translate(text.GetText()), text.GetLayout());
	int width = -1;
	const string truncText = TruncateText(localized, width);
	const auto &layout = localized.GetLayout();
	if(width >= 0)
	{
		if(layout.align == Alignment::CENTER)
			x += (layout.width - width) / 2.;
		else if(layout.align == Alignment::RIGHT)
			x += layout.width - width;
	}
	DrawAliased(truncText, x, y, color);
}



void Font::Draw(const string &str, const Point &point, const Color &color) const
{
	DrawAliased(str, round(point.X()), round(point.Y()), color);
}



void Font::DrawAliased(const string &str, double x, double y, const Color &color) const
{
	// Display-only language hook: translate, then draw. The stored string is
	// never modified.
	DrawAliasedRaw(LanguagePacks::Translate(str), x, y, color);
}



void Font::DrawAliasedRaw(const string &str, double x, double y, const Color &color) const
{
	if(!shader || faces.empty() || !atlas)
		return;

	glUseProgram(shader->Object());
	glBindTexture(GL_TEXTURE_2D, atlas->Texture());

	if(Screen::Width() != screenWidth || Screen::Height() != screenHeight)
	{
		screenWidth = Screen::Width();
		screenHeight = Screen::Height();
		scale[0] = 2.f / screenWidth;
		scale[1] = -2.f / screenHeight;
	}
	glUniform2fv(scaleUniform, 1, scale);
	glUniform4fv(colorUniform, 1, color.Get());

	// Build the vertex data for all glyphs, then upload it as one buffer.
	vector<GLfloat> vertices;
	vertices.reserve(str.size() * 6);

	const float textX = static_cast<float>(x - 1.);
	const float textY = static_cast<float>(y);
	float penX = textX;
	bool underlineChar = false;
	bool doubleUnderlineChar = false;

	size_t pos = 0;
	while(pos < str.size())
	{
		const uint32_t codepoint = Utf8::DecodeCodePoint(str, pos);

		if(codepoint == U'_')
		{
			if(underlineChar)
				doubleUnderlineChar = true;
			underlineChar = showUnderlines;
			continue;
		}

		if(codepoint == U'\r' || codepoint == U'\n')
			continue;

		const GlyphCache &glyph = GetGlyph(codepoint);
		if(glyph.isWhitespace || !glyph.placed)
		{
			penX += glyph.advance;
			continue;
		}

		const float gx = penX + glyph.bearingX;
		const float gy = static_cast<float>(textY + ascender) - glyph.bearingY;
		const float gw = glyph.width;
		const float gh = glyph.height;
		const float u0 = glyph.uvRect[0];
		const float v0 = glyph.uvRect[1];
		const float u1 = glyph.uvRect[2];
		const float v1 = glyph.uvRect[3];

		// Two triangles per glyph.
		vertices.insert(vertices.end(), {gx, gy, u0, v0});
		vertices.insert(vertices.end(), {gx, gy + gh, u0, v1});
		vertices.insert(vertices.end(), {gx + gw, gy, u1, v0});
		vertices.insert(vertices.end(), {gx + gw, gy, u1, v0});
		vertices.insert(vertices.end(), {gx, gy + gh, u0, v1});
		vertices.insert(vertices.end(), {gx + gw, gy + gh, u1, v1});

		if(underlineChar)
		{
			const GlyphCache &underscore = GetGlyph(U'_');
			if(underscore.placed)
			{
				const float ux = penX + underscore.bearingX;
				const float uy = static_cast<float>(textY + ascender) - underscore.bearingY;
				const float uw = underscore.width;
				const float uh = underscore.height;
				const float su0 = underscore.uvRect[0];
				const float sv0 = underscore.uvRect[1];
				const float su1 = underscore.uvRect[2];
				const float sv1 = underscore.uvRect[3];

				const auto appendQuad = [&vertices](float qx, float qy, float qw, float qh,
					float q0, float p0, float q1, float p1)
				{
					vertices.insert(vertices.end(), {qx, qy, q0, p0});
					vertices.insert(vertices.end(), {qx, qy + qh, q0, p1});
					vertices.insert(vertices.end(), {qx + qw, qy, q1, p0});
					vertices.insert(vertices.end(), {qx + qw, qy, q1, p0});
					vertices.insert(vertices.end(), {qx, qy + qh, q0, p1});
					vertices.insert(vertices.end(), {qx + qw, qy + qh, q1, p1});
				};
				appendQuad(ux, uy, uw, uh, su0, sv0, su1, sv1);

				if(doubleUnderlineChar)
				{
					appendQuad(ux, uy + UNDERLINE_OFFSET, uw, uh, su0, sv0, su1, sv1);
					doubleUnderlineChar = false;
				}
			}
			underlineChar = false;
		}

		penX += glyph.advance;
	}

	if(!vertices.empty())
	{
		// Upload the whole batch and draw it with a single draw call.
		static GLuint vao = 0;
		static GLuint vbo = 0;
		static GLint vertAttrib = 0;
		static GLint texCoordAttrib = 0;
		if(!vbo)
		{
			vertAttrib = shader->Attrib("vert");
			texCoordAttrib = shader->Attrib("texCoordIn");

			if(OpenGL::HasVaoSupport())
			{
				glGenVertexArrays(1, &vao);
				glBindVertexArray(vao);
			}

			glGenBuffers(1, &vbo);
			glBindBuffer(GL_ARRAY_BUFFER, vbo);
		}

		constexpr auto stride = 4 * sizeof(GLfloat);
		if(OpenGL::HasVaoSupport())
		{
			glBindVertexArray(vao);
			// The buffer to upload to is the one bound to GL_ARRAY_BUFFER, which
			// is context state (not part of the VAO), so it must be bound here
			// again, every draw: other drawing code may have rebound it.
			glBindBuffer(GL_ARRAY_BUFFER, vbo);
			glEnableVertexAttribArray(vertAttrib);
			glVertexAttribPointer(vertAttrib, 2, GL_FLOAT, GL_FALSE, stride, nullptr);
			glEnableVertexAttribArray(texCoordAttrib);
			glVertexAttribPointer(texCoordAttrib, 2, GL_FLOAT, GL_FALSE, stride,
				reinterpret_cast<const GLvoid *>(2 * sizeof(GLfloat)));
		}
		else
		{
			glBindBuffer(GL_ARRAY_BUFFER, vbo);
			glEnableVertexAttribArray(vertAttrib);
			glVertexAttribPointer(vertAttrib, 2, GL_FLOAT, GL_FALSE, stride, nullptr);
			glEnableVertexAttribArray(texCoordAttrib);
			glVertexAttribPointer(texCoordAttrib, 2, GL_FLOAT, GL_FALSE, stride,
				reinterpret_cast<const GLvoid *>(2 * sizeof(GLfloat)));
		}

		glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(GLfloat), vertices.data(), GL_STREAM_DRAW);
		glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size() / 4));

		if(OpenGL::HasVaoSupport())
			glBindVertexArray(0);
		else
		{
			glDisableVertexAttribArray(vertAttrib);
			glDisableVertexAttribArray(texCoordAttrib);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
		}
	}

	glUseProgram(0);
}



int Font::Width(const string &str, char after) const
{
	// Display-only language hook: measure the translated text, so layout
	// matches what will be drawn.
	const string &text = LanguagePacks::Translate(str);
	return WidthRawString(text.c_str(), after);
}



int Font::Width(const char *str, size_t length, char after) const
{
	const string substr(str, length);
	const string &text = LanguagePacks::Translate(substr);
	return WidthRawString(text.c_str(), after);
}



int Font::FormattedWidth(const DisplayText &text, char after) const
{
	// Translate before measuring and truncating, so the layout matches the text
	// that will be drawn.
	const DisplayText localized(LanguagePacks::Translate(text.GetText()), text.GetLayout());
	int width = -1;
	const string truncText = TruncateText(localized, width);
	return width < 0 ? WidthRawString(truncText.c_str(), after) : width;
}



int Font::Height() const noexcept
{
	return height;
}



int Font::Space() const noexcept
{
	return static_cast<int>(space);
}



void Font::ShowUnderlines(bool show) noexcept
{
	showUnderlines = show || Preferences::Has("Always underline shortcuts");
}



int Font::WidthRawString(const char *str, char after) const
{
	float width = 0.f;

	const char *it = str;
	while(it && *it)
	{
		const uint32_t codepoint = DecodeNextUtf8(it);
		if(codepoint == U'_')
			continue;
		width += GetGlyph(codepoint).advance;
	}

	// The trailing "after" character is not included: this width must match
	// what DrawAliased actually draws, or centered and right-aligned text
	// (e.g. button labels) drifts sideways by half of its width.

	return static_cast<int>(width);
}



int Font::WidthRawString(const char *str, size_t length, char after) const
{
	const string s(str, length);
	return WidthRawString(s.c_str(), after);
}



string Font::TruncateText(const DisplayText &text, int &width) const
{
	width = -1;
	const auto &layout = text.GetLayout();
	const string &str = text.GetText();
	if(layout.width < 0 || (layout.align == Alignment::LEFT && layout.truncate == Truncate::NONE))
		return str;
	width = layout.width;
	switch(layout.truncate)
	{
		case Truncate::NONE:
			width = WidthRawString(str.c_str());
			return str;
		case Truncate::FRONT:
			return TruncateFront(str, width);
		case Truncate::MIDDLE:
			return TruncateMiddle(str, width);
		case Truncate::BACK:
		default:
			return TruncateBack(str, width);
	}
}



string Font::TruncateBack(const string &str, int &width) const
{
	return TruncateEndsOrMiddle(str, width,
		[](const string &str, int charCount)
		{
			return str.substr(0, PrefixBytes(str, charCount)) + "...";
		});
}



string Font::TruncateFront(const string &str, int &width) const
{
	return TruncateEndsOrMiddle(str, width,
		[](const string &str, int charCount)
		{
			return "..." + str.substr(SuffixStartOffset(str, charCount));
		});
}



string Font::TruncateMiddle(const string &str, int &width) const
{
	return TruncateEndsOrMiddle(str, width,
		[](const string &str, int charCount)
		{
			return TruncateMiddleCodepoints(str, charCount);
		});
}



string Font::TruncateEndsOrMiddle(const string &str, int &width,
	function<string(const string &, int)> getResultString) const
{
	int firstWidth = WidthRawString(str.c_str());
	if(firstWidth <= width)
	{
		width = firstWidth;
		return str;
	}

	int workingChars = 0;
	int workingWidth = 0;

	int low = 0, high = str.size() - 1;
	while(low <= high)
	{
		// Think "how many chars to take from both ends, omitting in the middle".
		int nextChars = (low + high) / 2;
		int nextWidth = WidthRawString(getResultString(str, nextChars).c_str());
		if(nextWidth <= width)
		{
			if(nextChars > workingChars)
			{
				workingChars = nextChars;
				workingWidth = nextWidth;
			}
			low = nextChars + (nextChars == low);
		}
		else
			high = nextChars - 1;
	}
	width = workingWidth;
	return getResultString(str, workingChars);
}