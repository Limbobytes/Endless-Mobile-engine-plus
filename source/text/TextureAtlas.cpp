/* TextureAtlas.cpp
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

#include "TextureAtlas.h"

#include <vector>

using namespace std;



TextureAtlas::TextureAtlas(int width, int height)
	: atlasWidth(width), atlasHeight(height)
{
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	// Use the sized internal format GL_R8 so both desktop OpenGL 3.0+ and
	// OpenGL ES 3.0 accept the single-channel atlas. Zero-initialize it so
	// that glyph padding stays clear.
	vector<unsigned char> empty(static_cast<size_t>(atlasWidth) * atlasHeight, 0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, atlasWidth, atlasHeight, 0,
		GL_RED, GL_UNSIGNED_BYTE, empty.data());
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}



TextureAtlas::~TextureAtlas()
{
	if(texture)
		glDeleteTextures(1, &texture);
}



bool TextureAtlas::Allocate(int width, int height, int *x, int *y)
{
	// Add a 1px padding on each side to prevent bilinear sampling bleed.
	width += 2;
	height += 2;

	// Check if we need to start a new row.
	if(currentX + width > atlasWidth)
	{
		currentX = 0;
		currentY += rowHeight;
		rowHeight = 0;
	}

	// Check if we have enough vertical space.
	if(currentY + height > atlasHeight)
		return false;

	*x = currentX + 1;
	*y = currentY + 1;
	currentX += width;
	if(height > rowHeight)
		rowHeight = height;

	return true;
}



void TextureAtlas::Upload(int x, int y, int width, int height, int pitch, const unsigned char *data)
{
	glBindTexture(GL_TEXTURE_2D, texture);

	// FreeType glyph bitmaps use 1-byte row alignment. Upload row by row, so
	// that a padded row pitch is handled correctly.
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

	for(int row = 0; row < height; ++row)
		glTexSubImage2D(GL_TEXTURE_2D, 0, x, y + row, width, 1, GL_RED, GL_UNSIGNED_BYTE,
			data + static_cast<size_t>(row) * pitch);

	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}



void TextureAtlas::SetState(int x, int y, int rowHeight)
{
	currentX = x;
	currentY = y;
	this->rowHeight = rowHeight;
}



void TextureAtlas::GetState(int *x, int *y, int *rowHeight) const
{
	if(x)
		*x = currentX;
	if(y)
		*y = currentY;
	if(rowHeight)
		*rowHeight = this->rowHeight;
}



void TextureAtlas::UploadRows(int rows, const unsigned char *data)
{
	if(rows <= 0 || rows > atlasHeight || !data)
		return;

	glBindTexture(GL_TEXTURE_2D, texture);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, atlasWidth, rows, GL_RED, GL_UNSIGNED_BYTE, data);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}



vector<unsigned char> TextureAtlas::ReadUsedRows(int *rows) const
{
	if(rows)
		*rows = 0;

	// The rows the cursor has advanced past hold every packed glyph; the
	// current partial row (from currentY up) is covered by rowHeight.
	const int used = min(currentY + rowHeight, atlasHeight);
	if(used <= 0)
		return {};

	// Reading a texture back requires attaching it to a framebuffer.
	GLint boundFbo = 0;
	GLint boundTexture = 0;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &boundFbo);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &boundTexture);

	GLuint fbo = 0;
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

	vector<unsigned char> data;
	if(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
	{
		data.resize(static_cast<size_t>(atlasWidth) * used);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, atlasWidth, used, GL_RED, GL_UNSIGNED_BYTE, data.data());
		glPixelStorei(GL_PACK_ALIGNMENT, 4);
		if(rows)
			*rows = used;

		// No flip: the attachment maps texture row 0 (t = 0) to framebuffer
		// row 0, which is where glReadPixels starts, so the buffer already
		// holds the atlas rows top-down - the same order UploadRows expects.
	}

	glBindFramebuffer(GL_FRAMEBUFFER, boundFbo);
	glDeleteFramebuffers(1, &fbo);
	return data;
}



GLuint TextureAtlas::Texture() const
{
	return texture;
}



int TextureAtlas::Width() const
{
	return atlasWidth;
}



int TextureAtlas::Height() const
{
	return atlasHeight;
}