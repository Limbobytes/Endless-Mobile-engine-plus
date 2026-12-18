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
#include "../GameData.h"
#include "../Logger.h"
#include "../Point.h"
#include "../Preferences.h"
#include "../Screen.h"
#include "Truncate.h"
#include "Utf8.h"

#include <SDL2/SDL_ttf.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace std;

namespace {
	bool showUnderlines = false;

	// Pixel padding around each glyph in the texture atlas, to avoid bleeding
	// of neighboring glyphs when the texture is filtered linearly.
	constexpr int ATLAS_PADDING = 2;
	// Atlas sizes: the atlas starts at the minimum size and doubles when full,
	// up to the maximum size.
	constexpr int MIN_ATLAS_SIZE = 1024;
	constexpr int MAX_ATLAS_SIZE = 4096;

	// Shared VAO and VBO quad (0,0) -> (1,1), as with the previous bitmap font.
	GLuint vao = 0;
	GLuint vbo = 0;

	GLint colorI = 0;
	GLint scaleI = 0;
	GLint positionI = 0;
	GLint sizeI = 0;
	GLint uvI = 0;
	GLint atlasSizeI = 0;

	GLint vertI;
	GLint cornerI;

	void EnableAttribArrays()
	{
		// Connect the xy to the "vert" attribute of the vertex shader.
		constexpr auto stride = 4 * sizeof(GLfloat);
		glEnableVertexAttribArray(vertI);
		glVertexAttribPointer(vertI, 2, GL_FLOAT, GL_FALSE, stride, nullptr);

		glEnableVertexAttribArray(cornerI);
		glVertexAttribPointer(cornerI, 2, GL_FLOAT, GL_FALSE,
			stride, reinterpret_cast<const GLvoid *>(2 * sizeof(GLfloat)));
	}

	// Encode a code point as UTF-8, returning the number of bytes written.
	int EncodeCodepoint(char *buffer, uint32_t codepoint)
	{
		if(codepoint < 0x80)
		{
			buffer[0] = static_cast<char>(codepoint);
			return 1;
		}
		if(codepoint < 0x800)
		{
			buffer[0] = static_cast<char>(0xC0 | (codepoint >> 6));
			buffer[1] = static_cast<char>(0x80 | (codepoint & 0x3F));
			return 2;
		}
		if(codepoint < 0x10000)
		{
			buffer[0] = static_cast<char>(0xE0 | (codepoint >> 12));
			buffer[1] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
			buffer[2] = static_cast<char>(0x80 | (codepoint & 0x3F));
			return 3;
		}
		buffer[0] = static_cast<char>(0xF0 | (codepoint >> 18));
		buffer[1] = static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
		buffer[2] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
		buffer[3] = static_cast<char>(0x80 | (codepoint & 0x3F));
		return 4;
	}

	// Decode the next UTF-8 code point of a NUL-terminated string, advancing
	// 'it'. Invalid bytes are consumed one at a time.
	uint32_t DecodeNext(const char *&it)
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



Font::FontFace::FontFace(FontFace &&other) noexcept
{
	*this = move(other);
}



Font::FontFace &Font::FontFace::operator=(FontFace &&other) noexcept
{
	if(this != &other)
	{
		if(font)
			TTF_CloseFont(static_cast<TTF_Font *>(font));
		if(texture)
			glDeleteTextures(1, &texture);

		path = move(other.path);
		font = other.font;
		texture = other.texture;
		glyphs = move(other.glyphs);
		atlasWidth = other.atlasWidth;
		atlasHeight = other.atlasHeight;
		penX = other.penX;
		penY = other.penY;
		shelfHeight = other.shelfHeight;
		ascent = other.ascent;
		spaceAdvance = other.spaceAdvance;

		other.font = nullptr;
		other.texture = 0;
		other.atlasWidth = other.atlasHeight = 0;
		other.penX = other.penY = other.shelfHeight = 0;
	}
	return *this;
}



Font::FontFace::~FontFace()
{
	if(font)
		TTF_CloseFont(static_cast<TTF_Font *>(font));
	if(texture)
		glDeleteTextures(1, &texture);
}



Font::Font(const vector<filesystem::path> &faces, int size)
{
	Load(faces, size);
}



void Font::Load(const vector<filesystem::path> &faces, int size)
{
	pixelSize = (size == SIZE_18) ? 20 : 16;
	height = (size == SIZE_18) ? 18 : 16;

	for(const auto &path : faces)
	{
		if(!Files::Exists(path))
			continue;
		TTF_Font *ttf = TTF_OpenFont(path.c_str(), static_cast<int>(pixelSize));
		if(!ttf)
		{
			Logger::Log("Unable to load font \"" + path.string() + "\": " + TTF_GetError(),
				Logger::Level::WARNING);
			continue;
		}

		FontFace face;
		face.path = path;
		face.font = ttf;
		face.ascent = TTF_FontAscent(ttf);
		face.spaceAdvance = MeasureGlyph(face, U' ').advance;
		this->faces.push_back(move(face));
	}

	if(this->faces.empty())
	{
		Logger::Log("No usable fonts are loaded; text cannot be rendered.", Logger::Level::ERROR);
		baseline = height;
		space = pixelSize / 4 + 1;
	}
	else
	{
		baseline = this->faces.front().ascent;
		space = this->faces.front().spaceAdvance;
	}

	SetUpShader();
}



void Font::Draw(const DisplayText &text, const Point &point, const Color &color) const
{
	DrawAliased(text, round(point.X()), round(point.Y()), color);
}



void Font::DrawAliased(const DisplayText &text, double x, double y, const Color &color) const
{
	int width = -1;
	const string truncText = TruncateText(text, width);
	const auto &layout = text.GetLayout();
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
	if(faces.empty())
		return;

	glUseProgram(shader->Object());
	if(OpenGL::HasVaoSupport())
		glBindVertexArray(vao);
	else
	{
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
		EnableAttribArrays();
	}

	glUniform4fv(colorI, 1, color.Get());

	// Update the scale, only if the screen size has changed.
	if(Screen::Width() != screenWidth || Screen::Height() != screenHeight)
	{
		screenWidth = Screen::Width();
		screenHeight = Screen::Height();
		scale[0] = 2.f / screenWidth;
		scale[1] = -2.f / screenHeight;
	}
	glUniform2fv(scaleI, 1, scale);

	// Glyph quads are positioned relative to the text baseline.
	const int baseY = static_cast<int>(y) + baseline;
	int penX = static_cast<int>(x) - 1;
	const FontFace *previousFace = nullptr;
	uint32_t previousCodepoint = 0;
	bool isAfterSpace = true;
	bool underlineChar = false;

	const char *it = str.c_str();
	while(it && *it)
	{
		uint32_t codepoint = DecodeNext(it);

		if(codepoint == U'_')
		{
			underlineChar = showUnderlines;
			continue;
		}

		// Substitute typographic quotes, matching the original bitmap font.
		uint32_t actual = codepoint;
		if(codepoint == U'\'' || codepoint == U'"')
		{
			uint32_t substituted = SubstituteCodepoint(codepoint, isAfterSpace);
			if(substituted != codepoint && FaceForCodepoint(substituted))
				actual = substituted;
		}

		FontFace *glyphFace = FaceForCodepoint(actual);
		if(glyphFace)
		{
			// Bind the glyph atlas of this face when it changes.
			glActiveTexture(GL_TEXTURE0);
			if(currentTexture != glyphFace->texture)
			{
				glBindTexture(GL_TEXTURE_2D, glyphFace->texture);
				currentTexture = glyphFace->texture;
				glUniform2f(atlasSizeI, static_cast<float>(glyphFace->atlasWidth),
					static_cast<float>(glyphFace->atlasHeight));
			}

			const Glyph &glyph = RenderGlyph(*glyphFace, actual);
			const int advance = glyph.advance;

			if(previousFace == glyphFace && previousCodepoint && actual)
				penX += TTF_GetKerning(static_cast<TTF_Font *>(glyphFace->font),
					static_cast<Uint16>(previousCodepoint), static_cast<Uint16>(actual));

			if(underlineChar)
			{
				// Draw the underscore glyph stretched to cover the character.
				const Glyph &underscore = RenderGlyph(*glyphFace, U'_');
				if(underscore.rendered && underscore.hasInk && advance > 0)
				{
					glUniform2f(positionI, static_cast<float>(penX),
						static_cast<float>(baseY - underscore.maxy));
					glUniform2f(sizeI, static_cast<float>(advance),
						static_cast<float>(underscore.maxy - underscore.miny));
					glUniform4f(uvI, static_cast<float>(underscore.x), static_cast<float>(underscore.y),
						static_cast<float>(underscore.w), static_cast<float>(underscore.h));
					glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
				}
				underlineChar = false;
			}

			if(glyph.hasInk)
			{
				glUniform2f(positionI, static_cast<float>(penX + glyph.minx),
					static_cast<float>(baseY - glyph.maxy));
				glUniform2f(sizeI, static_cast<float>(glyph.maxx - glyph.minx),
					static_cast<float>(glyph.maxy - glyph.miny));
				glUniform4f(uvI, static_cast<float>(glyph.x), static_cast<float>(glyph.y),
					static_cast<float>(glyph.w), static_cast<float>(glyph.h));
				glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			}

			penX += advance;
			previousFace = glyphFace;
			previousCodepoint = actual;
		}
		else
		{
			// No font provides this glyph. Nothing is drawn for it.
			previousFace = nullptr;
			previousCodepoint = 0;
		}

		if(codepoint != U'\'' && codepoint != U'"')
			isAfterSpace = (codepoint == U' ' || codepoint == U'\t');
	}

	if(OpenGL::HasVaoSupport())
		glBindVertexArray(0);
	else
	{
		glDisableVertexAttribArray(vertI);
		glDisableVertexAttribArray(cornerI);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
	}
	glUseProgram(0);
}



int Font::Width(const string &str, char after) const
{
	return WidthRawString(str.c_str(), after);
}



int Font::FormattedWidth(const DisplayText &text, char after) const
{
	int width = -1;
	const string truncText = TruncateText(text, width);
	return width < 0 ? WidthRawString(truncText.c_str(), after) : width;
}



int Font::Height() const noexcept
{
	return height;
}



int Font::Space() const noexcept
{
	return space;
}



void Font::ShowUnderlines(bool show) noexcept
{
	showUnderlines = show || Preferences::Has("Always underline shortcuts");
}



const Font::Glyph &Font::MeasureGlyph(FontFace &face, uint32_t codepoint) const
{
	// Code points outside the BMP cannot be looked up by SDL_ttf.
	if(codepoint > 0xFFFF)
		return MissingGlyph(codepoint);

	Glyph &glyph = face.glyphs[codepoint];
	if(glyph.measured)
		return glyph;

	glyph.measured = true;
	TTF_Font *ttf = static_cast<TTF_Font *>(face.font);
	if(!TTF_GlyphIsProvided(ttf, static_cast<Uint16>(codepoint)))
		return glyph;

	int minx = 0;
	int maxx = 0;
	int miny = 0;
	int maxy = 0;
	int advance = 0;
	if(TTF_GlyphMetrics(ttf, static_cast<Uint16>(codepoint), &minx, &maxx, &miny, &maxy, &advance))
		// Error: leave the glyph empty.
		return glyph;

	glyph.minx = minx;
	glyph.maxx = max(maxx, minx + 1);
	glyph.miny = miny;
	glyph.maxy = max(maxy, miny + 1);
	glyph.advance = max(0, advance);
	glyph.hasInk = (glyph.maxx > glyph.minx) || (glyph.maxy > glyph.miny);
	return glyph;
}



bool Font::UploadGlyph(FontFace &face, uint32_t codepoint) const
{
	// Read the metrics first, copying the fields out of the cache before any
	// atlas growth may invalidate the cache entry.
	const Glyph &metrics = MeasureGlyph(face, codepoint);
	const bool hasInk = metrics.hasInk;
	const int advance = metrics.advance;

	char buffer[5];
	const int length = EncodeCodepoint(buffer, codepoint);
	buffer[length] = '\0';
	const SDL_Color white = {255, 255, 255, 255};
	SDL_Surface *surface = TTF_RenderUTF8_Blended(static_cast<TTF_Font *>(face.font), buffer, white);
	if(!surface || surface->w <= 0 || surface->h <= 0)
	{
		// Invisible or failed glyph: treat as non-rendering, but still measured.
		Glyph &entry = face.glyphs[codepoint];
		entry.rendered = true;
		if(surface)
			SDL_FreeSurface(surface);
		return false;
	}

	int x = 0;
	int y = 0;
	const bool reserved = ReserveAtlasSlot(face, surface->w, surface->h, x, y);
	if(reserved)
	{
		// Upload the surface as RGBA. The font shader only samples the alpha
		// channel, so the exact color ordering does not matter.
		glBindTexture(GL_TEXTURE_2D, face.texture);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, surface->w, surface->h,
			GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

		Glyph &entry = face.glyphs[codepoint];
		entry.x = x;
		entry.y = y;
		entry.w = surface->w;
		entry.h = surface->h;
		entry.rendered = true;
		entry.hasInk = true;
	}

	SDL_FreeSurface(surface);
	return reserved;
}



const Font::Glyph &Font::RenderGlyph(FontFace &face, uint32_t codepoint) const
{
	Glyph &entry = face.glyphs[codepoint];
	if(entry.rendered)
		return entry;
	if(codepoint > 0xFFFF)
	{
		entry.measured = true;
		entry.rendered = true;
		return entry;
	}

	if(!entry.measured)
		MeasureGlyph(face, codepoint);

	UploadGlyph(face, codepoint);
	// Uploading may have grown the atlas and cleared the glyph cache, so fetch
	// the entry again rather than using a stale reference.
	return face.glyphs[codepoint];
}



bool Font::ReserveAtlasSlot(FontFace &face, int width, int height, int &outX, int &outY) const
{
	const int requestWidth = width + ATLAS_PADDING;
	const int requestHeight = height + ATLAS_PADDING;

	while(true)
	{
		if(face.atlasWidth == 0)
		{
			GrowAtlas(face);
			continue;
		}
		if(face.penX + requestWidth > face.atlasWidth)
		{
			// Wrap to the next shelf.
			face.penX = 0;
			face.penY += face.shelfHeight;
			face.shelfHeight = 0;
		}
		if(face.penY + requestHeight > face.atlasHeight)
		{
			if(face.atlasWidth >= MAX_ATLAS_SIZE)
				return false;
			GrowAtlas(face);
			continue;
		}
		break;
	}

	outX = face.penX;
	outY = face.penY;
	face.penX += requestWidth;
	face.shelfHeight = max(face.shelfHeight, requestHeight);
	return true;
}



void Font::GrowAtlas(FontFace &face) const
{
	const int newSize = face.atlasWidth == 0 ? MIN_ATLAS_SIZE
		: min(face.atlasWidth * 2, MAX_ATLAS_SIZE);

	if(face.texture)
		glDeleteTextures(1, &face.texture);
	face.texture = 0;
	face.atlasWidth = face.atlasHeight = 0;

	glGenTextures(1, &face.texture);
	glBindTexture(GL_TEXTURE_2D, face.texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, newSize, newSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

	// Every cached placement is now invalid; the glyphs are re-rendered on demand.
	face.glyphs.clear();
	face.atlasWidth = face.atlasHeight = newSize;
	face.penX = face.penY = face.shelfHeight = 0;
	currentTexture = 0;
}



Font::FontFace *Font::FaceForCodepoint(uint32_t codepoint) const
{
	if(codepoint > 0xFFFF)
		return nullptr;

	for(auto &face : faces)
		if(TTF_GlyphIsProvided(static_cast<TTF_Font *>(face.font), static_cast<Uint16>(codepoint)))
			return const_cast<FontFace *>(&face);

	return nullptr;
}



const Font::Glyph &Font::MissingGlyph(uint32_t codepoint) const
{
	// A static empty glyph: code points that no font provides draw nothing.
	static thread_local Glyph missing;
	missing = Glyph();
	return missing;
}



uint32_t Font::SubstituteCodepoint(uint32_t codepoint, bool isAfterSpace) noexcept
{
	// Curly quotes, mirroring the original bitmap font behavior.
	if(codepoint == U'\'')
		return isAfterSpace ? U'\u2018' : U'\u2019';
	if(codepoint == U'"')
		return isAfterSpace ? U'\u201C' : U'\u201D';
	return codepoint;
}



void Font::SetUpShader() const
{
	shader = GameData::Shaders().Get("font");
	// Initialize the shared parameters only once.
	if(!vbo)
	{
		vertI = shader->Attrib("vert");
		cornerI = shader->Attrib("corner");

		glUseProgram(shader->Object());
		glUniform1i(shader->Uniform("tex"), 0);
		glUseProgram(0);

		// Create the VAO and VBO.
		if(OpenGL::HasVaoSupport())
		{
			glGenVertexArrays(1, &vao);
			glBindVertexArray(vao);
		}

		glGenBuffers(1, &vbo);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);

		GLfloat vertices[] = {
				0.f, 0.f, 0.f, 0.f,
				0.f, 1.f, 0.f, 1.f,
				1.f, 0.f, 1.f, 0.f,
				1.f, 1.f, 1.f, 1.f
		};
		glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

		if(OpenGL::HasVaoSupport())
			EnableAttribArrays();

		glBindBuffer(GL_ARRAY_BUFFER, 0);
		if(OpenGL::HasVaoSupport())
			glBindVertexArray(0);

		colorI = shader->Uniform("color");
		scaleI = shader->Uniform("scale");
		positionI = shader->Uniform("position");
		sizeI = shader->Uniform("size");
		uvI = shader->Uniform("uv");
		atlasSizeI = shader->Uniform("atlasSize");
	}

	// We must update the screen size next time we draw.
	screenWidth = 0;
	screenHeight = 0;
}



int Font::WidthRawString(const char *str, char after) const
{
	int width = 0;
	const FontFace *previousFace = nullptr;
	uint32_t previousCodepoint = 0;
	const uint32_t afterCodepoint = static_cast<uint32_t>(static_cast<unsigned char>(after));

	// Walk the UTF-8 code points of the string.
	const char *it = str;
	while(it && *it)
	{
		uint32_t codepoint = DecodeNext(it);
		if(codepoint == U'_')
			continue;

		// Substitute typographic quotes, matching the original bitmap font.
		uint32_t actual = codepoint;
		if(codepoint == U'\'' || codepoint == U'"')
		{
			uint32_t substituted = SubstituteCodepoint(codepoint, previousCodepoint == U' ');
			if(substituted != codepoint && FaceForCodepoint(substituted))
				actual = substituted;
		}

		const FontFace *face = FaceForCodepoint(actual);
		if(face)
		{
			const Glyph &glyph = MeasureGlyph(const_cast<FontFace &>(*face), actual);
			if(previousFace == face && previousCodepoint && actual)
				width += TTF_GetKerning(static_cast<TTF_Font *>(face->font),
					static_cast<Uint16>(previousCodepoint), static_cast<Uint16>(actual));
			width += glyph.advance;
			previousFace = face;
			previousCodepoint = actual;
		}
		else
		{
			previousFace = nullptr;
			previousCodepoint = 0;
		}
	}

	// Account for the trailing character, as the original bitmap font did.
	if(afterCodepoint)
	{
		const FontFace *face = FaceForCodepoint(afterCodepoint);
		if(face)
		{
			const Glyph &glyph = MeasureGlyph(const_cast<FontFace &>(*face), afterCodepoint);
			if(previousFace == face && previousCodepoint)
				width += TTF_GetKerning(static_cast<TTF_Font *>(face->font),
					static_cast<Uint16>(previousCodepoint), static_cast<Uint16>(afterCodepoint));
			width += glyph.advance;
		}
	}

	return width;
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