/* GlyphCacheArchive.h
Copyright (c) 2026 by the ES-Rework contributors

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; not even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <filesystem>

class TaskQueue;



// The active language pack's glyph cache: a zip archive in the cache
// directory holding the glyph atlas that the loading screen warmed up for the
// pack's text (the rendered glyph bitmaps plus the code point -> atlas
// mapping), so that starting the game with the same pack does not pay the
// FreeType rasterizing cost of its text again.
//
// The archive is keyed on the pack itself: it records the pack's name and its
// manifest `pkg_version`, the engine version, and the font chain the glyphs
// were rendered with, and it is rebuilt from scratch when any of them no
// longer matches. Packs without a `pkg_version` field never read or write the
// cache, and a glyph missing from a stale cache is simply rasterized on
// first use, like it would be without the cache.
class GlyphCacheArchive {
public:
	// Restore the glyph cache of the active language pack, if it exists and
	// matches the pack, engine, and font chain it was saved with. Returns
	// false - leaving the fonts untouched - when there is no cache, the pack
	// has no `pkg_version`, or the recorded state differs; the caller then
	// warms the cache the usual way.
	static bool TryLoad();

	// Save the current glyph state as the pack's cache. The glyph maps and
	// the atlas pixels are exported on the calling (GL) thread; the archive
	// is then compressed and written in a background task, into a temporary
	// file that replaces the archive atomically when complete, so a crash
	// cannot leave a truncated cache behind. Does nothing when the active
	// pack has no `pkg_version`.
	static void Save(TaskQueue &queue);

	// The archive's path: the cache directory's "glyph-cache.zip".
	static const std::filesystem::path &Path();
};
