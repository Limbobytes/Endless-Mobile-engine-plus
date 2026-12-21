/* ZipFile.cpp
Copyright (c) 2025 by tibetiroka

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.

Modified by the ES-Rework contributors (2026): the minizip backend was replaced
with a small zlib-based reader. The whole central directory is parsed once when
the zip is opened and kept in an in-memory index, so locating an entry is a hash
lookup instead of a scan from the beginning of the directory on every read.
*/

#include "ZipFile.h"

#include "Files.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <numeric>
#include <stdexcept>
#include <vector>

using namespace std;

namespace {
	// Zip record signatures, as stored (little-endian) on disk.
	constexpr uint32_t SIG_LOCAL = 0x04034b50;
	constexpr uint32_t SIG_CENTRAL = 0x02014b50;
	constexpr uint32_t SIG_EOCD64 = 0x06064b50;
	constexpr uint32_t SIG_EOCD64_LOCATOR = 0x07064b50;
	constexpr uint32_t SIG_EOCD = 0x06054b50;

	// Read a little-endian unsigned value of the given byte width.
	uint64_t ReadLE(const unsigned char *data, size_t width)
	{
		uint64_t value = 0;
		for(size_t i = width; i-- > 0;)
			value = (value << 8) | data[i];
		return value;
	}
}



ZipFile::ZipFile(const filesystem::path &zipPath)
	: basePath(zipPath)
{
	file = fopen(zipPath.string().c_str(), "rb");
	if(!file)
		throw runtime_error("Failed to open ZIP file" + zipPath.generic_string());

	if(!ReadCentralDirectory())
	{
		fclose(file);
		file = nullptr;
		throw runtime_error("Failed to read ZIP central directory: " + zipPath.generic_string());
	}
}



ZipFile::~ZipFile()
{
	if(file)
		fclose(file);
}



bool ZipFile::ReadCentralDirectory()
{
	// Locate the end-of-central-directory record by scanning backwards from the
	// end of the file. The record is the last 22 bytes plus a comment of at most
	// 65535 bytes; a zip64 locator (20 bytes) and record (56 bytes) may sit just
	// before it.
	uintmax_t fileSize = filesystem::file_size(basePath);
	uintmax_t tailSize = min<uintmax_t>(65535 + 22 + 20 + 64, fileSize);
	if(tailSize < 22)
		return false;
	vector<unsigned char> tail(tailSize);
	if(fseeko(file, static_cast<off_t>(fileSize - tailSize), SEEK_SET)
			|| fread(tail.data(), 1, tailSize, file) != tailSize)
		return false;

	// Find the EOCD, verifying that it ends exactly at the file's end (a comment
	// may contain bytes that look like the signature).
	size_t eocdPos = string::npos;
	for(size_t pos = tailSize - 22; pos + 22 <= tailSize; --pos)
	{
		if(ReadLE(&tail[pos], 4) != SIG_EOCD)
			continue;
		uint32_t commentLen = static_cast<uint32_t>(ReadLE(&tail[pos + 20], 2));
		if(pos + 22 + commentLen == tailSize)
		{
			eocdPos = pos;
			break;
		}
	}
	if(eocdPos == string::npos)
		return false;

	uint32_t entriesTotal = static_cast<uint32_t>(ReadLE(&tail[eocdPos + 10], 2));
	uint64_t cdSize = ReadLE(&tail[eocdPos + 12], 4);
	uint64_t cdOffset = ReadLE(&tail[eocdPos + 16], 4);

	// ZIP64: the 32-bit fields are saturated; the real values live in a zip64
	// end-of-central-directory record referenced by a locator before the EOCD.
	if(entriesTotal == 0xFFFF || cdSize == 0xFFFFFFFF || cdOffset == 0xFFFFFFFF)
	{
		if(eocdPos < 20 || ReadLE(&tail[eocdPos - 20], 4) != SIG_EOCD64_LOCATOR)
			return false;
		uint64_t eocd64Offset = ReadLE(&tail[eocdPos - 12], 8);
		if(fseeko(file, static_cast<off_t>(eocd64Offset), SEEK_SET))
			return false;
		unsigned char record[56];
		if(fread(record, 1, sizeof(record), file) != sizeof(record) || ReadLE(record, 4) != SIG_EOCD64)
			return false;
		entriesTotal = static_cast<uint32_t>(ReadLE(record + 32, 8));
		cdSize = ReadLE(record + 40, 8);
		cdOffset = ReadLE(record + 48, 8);
	}
	if(cdOffset + cdSize > fileSize)
		return false;

	// Read and parse the central directory.
	vector<unsigned char> cd(cdSize);
	if(fseeko(file, static_cast<off_t>(cdOffset), SEEK_SET)
			|| (cdSize && fread(cd.data(), 1, cdSize, file) != cdSize))
		return false;

	entries.clear();
	index.clear();
	size_t pos = 0;
	for(uint32_t i = 0; i < entriesTotal; ++i)
	{
		if(pos + 46 > cdSize || ReadLE(&cd[pos], 4) != SIG_CENTRAL)
			break;
		Entry entry;
		entry.flags = static_cast<uint16_t>(ReadLE(&cd[pos + 8], 2));
		entry.method = static_cast<uint16_t>(ReadLE(&cd[pos + 10], 2));
		entry.compressed = ReadLE(&cd[pos + 20], 4);
		entry.uncompressed = ReadLE(&cd[pos + 24], 4);
		uint32_t nameLen = static_cast<uint32_t>(ReadLE(&cd[pos + 28], 2));
		uint32_t extraLen = static_cast<uint32_t>(ReadLE(&cd[pos + 30], 2));
		uint32_t commentLen = static_cast<uint32_t>(ReadLE(&cd[pos + 32], 2));
		entry.localHeader = ReadLE(&cd[pos + 42], 4);
		if(pos + 46 + nameLen + extraLen + commentLen > cdSize || nameLen == 0)
			break;

		// A zip64 extra field carries the 64-bit values for saturated fields.
		if(entry.compressed == 0xFFFFFFFF || entry.uncompressed == 0xFFFFFFFF || entry.localHeader == 0xFFFFFFFF)
		{
			const unsigned char *extra = &cd[pos + 46 + nameLen];
			uint32_t remaining = extraLen;
			while(remaining >= 4)
			{
				uint16_t headerId = static_cast<uint16_t>(ReadLE(extra, 2));
				uint16_t dataSize = static_cast<uint16_t>(ReadLE(extra + 2, 2));
				if(headerId == 0x0001 && dataSize >= 8)
				{
					uint32_t extraPos = 4;
					if(entry.uncompressed == 0xFFFFFFFF && extraPos + 8 <= 4u + dataSize)
						entry.uncompressed = ReadLE(extra + extraPos, 8), extraPos += 8;
					if(entry.compressed == 0xFFFFFFFF && extraPos + 8 <= 4u + dataSize)
						entry.compressed = ReadLE(extra + extraPos, 8), extraPos += 8;
					if(entry.localHeader == 0xFFFFFFFF && extraPos + 8 <= 4u + dataSize)
						entry.localHeader = ReadLE(extra + extraPos, 8), extraPos += 8;
					break;
				}
				extra += 4 + dataSize;
				remaining = remaining > 4 + dataSize ? remaining - 4 - dataSize : 0;
			}
		}

		entry.name.assign(reinterpret_cast<const char *>(&cd[pos + 46]), nameLen);
		index.emplace(entry.name, entries.size());
		entries.push_back(std::move(entry));
		pos += 46 + nameLen + extraLen + commentLen;
	}

	// Check whether this zip has a single top-level directory (such as high-dpi.zip/high-dpi).
	for(const Entry &entry : entries)
	{
		if(!entry.name.empty() && entry.name.back() == '/')
			continue;
		filesystem::path zipEntry(entry.name);
		auto first = zipEntry.begin();
		if(first == zipEntry.end())
			continue;
		if(topLevelDirectory.empty())
			topLevelDirectory = *first;
		else if(*first != topLevelDirectory)
		{
			topLevelDirectory.clear();
			break;
		}
	}
	return true;
}



vector<filesystem::path> ZipFile::ListFiles(const filesystem::path &directory, bool recursive, bool directories) const
{
	filesystem::path relative = GetPathInZip(directory);
	vector<filesystem::path> fileList;

	for(const Entry &entry : entries)
	{
		filesystem::path zipEntry(entry.name);
		bool isDirectory = !entry.name.empty() && entry.name.back() == '/';
		bool isValidSubtree = Files::IsParent(relative, zipEntry);
		bool isDirectChild = distance(zipEntry.begin(), zipEntry.end()) == distance(relative.begin(), relative.end()) + 1;

		if(isValidSubtree && isDirectory == directories && (!isDirectChild || recursive))
			fileList.push_back(GetGlobalPath(zipEntry));
	}
	return fileList;
}



bool ZipFile::Exists(const filesystem::path &filePath) const
{
	filesystem::path relative = GetPathInZip(filePath);
	string name = relative.generic_string();

	return index.count(name) != 0 || index.count(name + "/") != 0;
}



uint64_t ZipFile::DataOffset(const Entry &entry) const
{
	// The local file header carries its own name/extra lengths, which may differ
	// from the central directory's; the data follows them.
	unsigned char header[30];
	if(fseeko(file, static_cast<off_t>(entry.localHeader), SEEK_SET)
			|| fread(header, 1, sizeof(header), file) != sizeof(header))
		return 0;
	if(ReadLE(header, 4) != SIG_LOCAL)
		return 0;
	uint32_t nameLen = static_cast<uint32_t>(ReadLE(header + 26, 2));
	uint32_t extraLen = static_cast<uint32_t>(ReadLE(header + 28, 2));
	return entry.localHeader + 30 + nameLen + extraLen;
}



string ZipFile::ReadFile(const filesystem::path &filePath) const
{
	filesystem::path relative = GetPathInZip(filePath);
	auto it = index.find(relative.generic_string());
	if(it == index.end())
		return {};

	const Entry &entry = entries[it->second];
	// Encrypted entries and unsupported compression methods cannot be read
	// (this matches the previous locator-based behavior: reading fails).
	if((entry.flags & 0x1) || (entry.method != 0 && entry.method != 8))
		return {};

	string contents;
	contents.resize(entry.uncompressed);
	if(contents.empty())
		return contents;
	uint64_t dataOffset = DataOffset(entry);
	if(!dataOffset)
		return {};

	if(fseeko(file, static_cast<off_t>(dataOffset), SEEK_SET))
		return {};

	if(entry.method == 0)
	{
		// Stored: the data is the file content as-is.
		if(fread(&contents[0], 1, entry.uncompressed, file) != entry.uncompressed)
			return {};
		return contents;
	}

	// Deflate: inflate the raw compressed stream into the output buffer.
	z_stream stream;
	memset(&stream, 0, sizeof(stream));
	if(inflateInit2(&stream, -MAX_WBITS) != Z_OK)
		return {};

	vector<unsigned char> input(65536);
	uint64_t remaining = entry.compressed;
	size_t produced = 0;
	bool complete = false;
	while(!complete)
	{
		size_t want = static_cast<size_t>(min<uint64_t>(input.size(), remaining));
		stream.next_in = input.data();
		stream.avail_in = static_cast<uInt>(want);
		if(want)
		{
			size_t got = fread(input.data(), 1, want, file);
			if(got != want)
				break;
			remaining -= got;
		}
		stream.next_out = reinterpret_cast<Bytef *>(&contents[0]) + produced;
		stream.avail_out = static_cast<uInt>(entry.uncompressed - produced);
		int ret = inflate(&stream, Z_NO_FLUSH);
		produced = entry.uncompressed - stream.avail_out;
		if(ret == Z_STREAM_END)
		{
			complete = produced == entry.uncompressed;
			break;
		}
		if(ret != Z_OK)
			break;
		if(!stream.avail_in && !remaining && produced < entry.uncompressed)
			break;
	}
	inflateEnd(&stream);

	if(!complete)
		return {};
	return contents;
}



filesystem::path ZipFile::GetPathInZip(const filesystem::path &path) const
{
	filesystem::path relative = path.lexically_relative(basePath);
	if(!topLevelDirectory.empty())
		relative = topLevelDirectory / relative;
	return relative;
}



filesystem::path ZipFile::GetGlobalPath(const filesystem::path &path) const
{
	if(path.empty())
		return path;

	// If this zip has a top-level directory, remove it from the path.
	if(!topLevelDirectory.empty())
		return basePath / accumulate(next(path.begin()), path.end(), filesystem::path{}, std::divides{});
	return basePath / path;
}