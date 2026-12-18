/* font.vert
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

// scale maps pixel coordinates to GL coordinates (-1 to 1).
uniform vec2 scale;
// The (x, y) coordinates of the top left corner of the quad.
uniform vec2 position;
// The size of the quad in pixels.
uniform vec2 size;
// The glyph rect in the font's texture atlas, in pixels: x, y, width, height.
uniform vec4 uv;
// The dimensions of the font's texture atlas, in pixels.
uniform vec2 atlasSize;

// Inputs from the VBO.
in vec2 vert;
in vec2 corner;

// Output to the fragment shader.
out vec2 texCoord;

// Draw a single glyph quad, taken from the font's texture atlas.
void main() {
	texCoord = (uv.xy + corner * uv.zw) / atlasSize;
	vec2 pos = position + vert * size;
	gl_Position = vec4(pos.x * scale.x, pos.y * scale.y, 0.f, 1.f);
}