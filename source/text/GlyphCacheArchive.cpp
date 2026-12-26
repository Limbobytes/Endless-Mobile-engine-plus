/* GlyphCacheArchive.cpp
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

#include "GlyphCacheArchive.h"

#include "../DataFile.h"
#include "../DataNode.h"
#include "../DataWriter.h"
#include "../Files.h"
#include "../GameVersion.h"
#include "../LanguagePacks.h"
#include "../Logger.h"
#include "../TaskQueue.h"
#include "../ZipFile.h"
#include "../ZipWriter.h"
#include "Font.h"
#include "FontRegistry.h"
#include "FontSet.h"
#include "GlyphCache.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <sstream>
#include <utility>
#include <vector>

using namespace std;

namespace {
	// The glyphs of one font size, plus the atlas pixels and the shelf-packing
	// cursor they were saved with.
	struct SavedFont {
		int size = 0;
		vector<Font::CachedGlyph> glyphs;
		vector<unsigned char> atlas;
		int rows = 0;
		int cursorX = 0;
		int cursorY = 0;
		int rowHeight = 0;
	};

	// Serialize the glyph map of one size: one line per code point, holding
	// the GlyphCache fields (bit 0 of the flags is isWhitespace, bit 1 is
	// placed).
	string SerializeGlyphs(const vector<Font::CachedGlyph> &glyphs)
	{
		DataWriter out;
		for(const Font::CachedGlyph &cached : glyphs)
		{
			const GlyphCache &glyph = cached.glyph;
			const int flags = (glyph.isWhitespace ? 1 : 0) | (glyph.placed ? 2 : 0);
			out.Write("g", cached.codepoint,
				glyph.uvRect[0], glyph.uvRect[1], glyph.uvRect[2], glyph.uvRect[3],
				glyph.advance, glyph.bearingX, glyph.bearingY, glyph.width, glyph.height,
				glyph.bitmapW, glyph.bitmapH, flags);
		}
		return out.SaveToString();
	}

	// Parse the glyph map of one size. Returns an empty vector on any
	// malformed line, which the caller treats as a cache mismatch.
	vector<Font::CachedGlyph> ParseGlyphs(const string &data)
	{
		vector<Font::CachedGlyph> glyphs;
		istringstream in(data);
		DataFile file(in);
		for(const DataNode &node : file)
		{
			if(node.Token(0) != "g" || node.Size() != 14)
				return {};

			Font::CachedGlyph cached;
			cached.codepoint = static_cast<uint32_t>(node.Value(1));
			GlyphCache &glyph = cached.glyph;
			for(int i = 0; i < 4; ++i)
				glyph.uvRect[i] = static_cast<float>(node.Value(2 + i));
			glyph.advance = static_cast<float>(node.Value(6));
			glyph.bearingX = static_cast<float>(node.Value(7));
			glyph.bearingY = static_cast<float>(node.Value(8));
			glyph.width = static_cast<float>(node.Value(9));
			glyph.height = static_cast<float>(node.Value(10));
			glyph.bitmapW = node.Value(11);
			glyph.bitmapH = node.Value(12);
			const int flags = node.Value(13);
			if(flags & ~3)
				return {};
			glyph.isWhitespace = flags & 1;
			glyph.placed = flags & 2;
			glyphs.push_back(std::move(cached));
		}
		return glyphs;
	}

	// The font chain as it is rendered with right now, as (path, face index)
	// pairs. Part of the cache's identity: glyphs rendered through a
	// different chain would be the wrong shapes and sizes.
	vector<pair<filesystem::path, int>> ChainFonts()
	{
		vector<pair<filesystem::path, int>> fonts;
		for(const FontSource &source : FontRegistry::BuildFontChain())
			fonts.emplace_back(source.path, source.faceIndex);
		return fonts;
	}

	// Whether the archive is in use at all: the active pack must declare a
	// `pkg_version`. Packs without one keep the uncached behavior.
	bool InUse(const LanguagePacks::Pack &pack)
	{
		return !pack.pkgVersion.empty();
	}
}



const filesystem::path &GlyphCacheArchive::Path()
{
	static const filesystem::path path = Files::Cache() / "glyph-cache.zip";
	return path;
}



bool GlyphCacheArchive::TryLoad()
{
	const LanguagePacks::Pack *pack = LanguagePacks::Active();
	if(!pack || !InUse(*pack) || !Files::Exists(Path()))
		return false;

	const auto start = chrono::steady_clock::now();
	try
	{
		ZipFile zip(Path());
		const filesystem::path root = Path();

		// The metadata the cache is keyed on: the pack's identity, the engine
		// that rendered the glyphs, the font chain they were rendered with,
		// and the atlas layout the coordinates refer to.
		string metaPack;
		string metaVersion;
		string metaEngine;
		vector<pair<filesystem::path, int>> metaFonts;
		int metaAtlasWidth = 0;
		int metaAtlasHeight = 0;
		struct SizeMeta {
			int size = 0;
			int rows = 0;
			int cursorX = 0;
			int cursorY = 0;
			int rowHeight = 0;
		};
		vector<SizeMeta> metaSizes;

		istringstream metaIn(zip.ReadFile(root / "meta.txt"));
		DataFile meta(metaIn);
		for(const DataNode &node : meta)
		{
			const string &key = node.Token(0);
			if(key == "pack" && node.Size() >= 2)
				metaPack = node.Token(1);
			else if(key == "pkg_version" && node.Size() >= 2)
				metaVersion = node.Token(1);
			else if(key == "engine" && node.Size() >= 2)
				metaEngine = node.Token(1);
			else if(key == "font" && node.Size() >= 3)
				metaFonts.emplace_back(filesystem::path(node.Token(1)), node.Value(2));
			else if(key == "atlas" && node.Size() >= 3)
			{
				metaAtlasWidth = node.Value(1);
				metaAtlasHeight = node.Value(2);
			}
			else if(key == "size" && node.Size() >= 6)
			{
				SizeMeta sizeMeta;
				sizeMeta.size = node.Value(1);
				sizeMeta.rows = node.Value(2);
				sizeMeta.cursorX = node.Value(3);
				sizeMeta.cursorY = node.Value(4);
				sizeMeta.rowHeight = node.Value(5);
				metaSizes.push_back(sizeMeta);
			}
		}

		if(metaPack != pack->name || metaVersion != pack->pkgVersion
			|| metaEngine != GameVersion::Running().ToString())
			return false;
		const vector<pair<filesystem::path, int>> chain = ChainFonts();
		if(metaFonts.size() != chain.size())
			return false;
		for(size_t i = 0; i < chain.size(); ++i)
			if(metaFonts[i].second != chain[i].second
				|| metaFonts[i].first != chain[i].first)
				return false;

		// Everything is staged before anything is applied, so a mismatch in
		// one font size leaves all of them untouched.
		const vector<int> sizes = FontSet::Sizes();
		map<int, SavedFont> staged;
		for(const SizeMeta &sizeMeta : metaSizes)
		{
			if(std::find(sizes.begin(), sizes.end(), sizeMeta.size) == sizes.end())
				return false;
			const Font &font = FontSet::Get(sizeMeta.size);
			// An empty glyph map is only consistent with an empty atlas.
			const bool expectEmpty = (sizeMeta.rows == 0);
			if(sizeMeta.rows < 0 || sizeMeta.rows > font.AtlasHeight()
				|| metaAtlasWidth != font.AtlasWidth() || metaAtlasHeight != font.AtlasHeight()
				|| sizeMeta.cursorX < 0 || sizeMeta.cursorX > font.AtlasWidth()
				|| sizeMeta.cursorY < 0 || sizeMeta.rowHeight < 0
				|| sizeMeta.cursorY + sizeMeta.rowHeight > font.AtlasHeight())
				return false;

			SavedFont &saved = staged[sizeMeta.size];
			saved.size = sizeMeta.size;
			saved.rows = sizeMeta.rows;
			saved.cursorX = sizeMeta.cursorX;
			saved.cursorY = sizeMeta.cursorY;
			saved.rowHeight = sizeMeta.rowHeight;
			saved.glyphs = ParseGlyphs(zip.ReadFile(
				root / ("glyphs-" + to_string(sizeMeta.size) + ".txt")));
			if(saved.glyphs.empty() != expectEmpty)
				return false;
			if(!saved.rows)
				continue;

			const string atlasData = zip.ReadFile(root / ("atlas-" + to_string(sizeMeta.size) + ".bin"));
			saved.atlas.assign(atlasData.begin(), atlasData.end());
			if(saved.atlas.size() != static_cast<size_t>(saved.rows) * static_cast<size_t>(font.AtlasWidth()))
				return false;
		}

		for(auto &it : staged)
		{
			Font &font = FontSet::GetMutable(it.first);
			SavedFont &saved = it.second;
			if(!saved.glyphs.empty() && !font.ImportGlyphs(saved.glyphs))
				return false;
			font.SetAtlasState(saved.cursorX, saved.cursorY, saved.rowHeight);
			font.UploadAtlasRows(saved.rows, saved.atlas.data());
		}

		size_t codepoints = 0;
		for(const auto &it : staged)
			codepoints += it.second.glyphs.size();
		const int64_t elapsedMs = chrono::duration_cast<chrono::milliseconds>(
			chrono::steady_clock::now() - start).count();
		Logger::Log("Loaded the glyph cache for the language pack \"" + pack->name + "\": "
			+ to_string(codepoints) + " code points in " + to_string(elapsedMs) + " ms.",
			Logger::Level::INFO);
		return true;
	}
	catch(const exception &e)
	{
		Logger::Log("Unable to load the glyph cache \"" + Path().string() + "\": "
			+ e.what() + "; the cache will be rebuilt.", Logger::Level::WARNING);
		return false;
	}
}



void GlyphCacheArchive::Save(TaskQueue &queue)
{
	const LanguagePacks::Pack *pack = LanguagePacks::Active();
	if(!pack || !InUse(*pack))
		return;

	// Export on the calling (GL) thread: the glyph maps are read while the
	// game draws, and the atlas pixels can only be read back where the GL
	// context is current. The background task only touches these owned copies.
	const vector<int> sizes = FontSet::Sizes();
	vector<SavedFont> saved;
	saved.reserve(sizes.size());
	int atlasWidth = 0;
	int atlasHeight = 0;
	size_t codepoints = 0;
	for(int size : sizes)
	{
		saved.emplace_back();
		SavedFont &font = saved.back();
		font.size = size;
		font.glyphs = FontSet::Get(size).ExportGlyphs();
		codepoints += font.glyphs.size();
		font.atlas = FontSet::Get(size).ReadAtlasRows(&font.rows);
		// The packing cursor is what the saved pixels were produced with;
		// restoring the atlas without it would allocate new glyphs on top of
		// the restored ones.
		FontSet::Get(size).AtlasState(&font.cursorX, &font.cursorY, &font.rowHeight);
		font.atlas.shrink_to_fit();
		if(!atlasWidth)
		{
			atlasWidth = FontSet::Get(size).AtlasWidth();
			atlasHeight = FontSet::Get(size).AtlasHeight();
		}
	}
	if(!codepoints || !atlasWidth)
		return;

	const string packName = pack->name;
	const string pkgVersion = pack->pkgVersion;
	const vector<pair<filesystem::path, int>> chainFonts = ChainFonts();

	queue.Run([saved = std::move(saved), packName, pkgVersion, chainFonts,
		atlasWidth, atlasHeight]()
	{
		const auto start = chrono::steady_clock::now();
		const filesystem::path &path = Path();
		const filesystem::path temporary = path.string() + ".tmp";

		ZipWriter writer;
		if(!writer.Create(temporary))
		{
			Logger::Log("Unable to write the glyph cache \"" + temporary.string() + "\".",
				Logger::Level::WARNING);
			return;
		}

		size_t codepoints = 0;
		for(const SavedFont &font : saved)
			codepoints += font.glyphs.size();

		DataWriter meta;
		meta.Write("pack", packName);
		meta.Write("pkg_version", pkgVersion);
		meta.Write("engine", GameVersion::Running().ToString());
		for(const auto &font : chainFonts)
			meta.Write("font", font.first.string(), font.second);
		meta.Write("atlas", atlasWidth, atlasHeight);
		for(const SavedFont &font : saved)
		{
			meta.Write("size", font.size, font.rows, font.cursorX, font.cursorY, font.rowHeight);
			writer.Add("glyphs-" + to_string(font.size) + ".txt", SerializeGlyphs(font.glyphs));
			if(font.rows)
				writer.Add("atlas-" + to_string(font.size) + ".bin",
					string(font.atlas.begin(), font.atlas.end()));
		}
		writer.Add("meta.txt", meta.SaveToString());

		if(!writer.Finish())
		{
			writer.Abort();
			Files::Delete(temporary);
			Logger::Log("Unable to finish the glyph cache \"" + temporary.string() + "\".",
				Logger::Level::WARNING);
			return;
		}

		// Replace the archive atomically, so a crash mid-write can only leave
		// the temporary file behind, never a truncated cache.
		error_code error;
		filesystem::rename(temporary, path, error);
		if(error)
		{
			// On Windows, rename does not replace an existing target.
			Files::Delete(path);
			error.clear();
			filesystem::rename(temporary, path, error);
		}
		if(error)
		{
			Files::Delete(temporary);
			Logger::Log("Unable to replace the glyph cache \"" + path.string() + "\": "
				+ error.message() + ".", Logger::Level::WARNING);
			return;
		}

		const int64_t elapsedMs = chrono::duration_cast<chrono::milliseconds>(
			chrono::steady_clock::now() - start).count();
		Logger::Log("Saved the glyph cache for the language pack \"" + packName + "\": "
			+ to_string(codepoints) + " code points in " + to_string(elapsedMs) + " ms.",
			Logger::Level::INFO);
	});
}
