/* ZipWriter.cpp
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

#include "ZipWriter.h"

#include <zlib.h>

#include <cstdio>

using namespace std;

namespace {
	// Zip record signatures, matching the ZipFile reader.
	constexpr uint32_t SIG_LOCAL = 0x04034b50;
	constexpr uint32_t SIG_CENTRAL = 0x02014b50;
	constexpr uint32_t SIG_EOCD = 0x06054b50;

	// The version needed to read a deflated entry (2.0). No zip64 fields are
	// written, so no higher version is required.
	constexpr uint16_t VERSION_NEEDED = 20;

	// Deflate with the raw stream (no zlib header), prioritizing speed: the
	// glyph cache data is largely empty space, which compresses well even at
	// the lowest level.
	int InitDeflate(z_stream &stream)
	{
		return deflateInit2(&stream, Z_BEST_SPEED, Z_DEFLATED, -MAX_WBITS, 8,
			Z_DEFAULT_STRATEGY);
	}
}



ZipWriter::~ZipWriter()
{
	// Finish() and Abort() both close the file; this is only a safety net.
	if(file)
		fclose(file);
}



bool ZipWriter::Create(const filesystem::path &path)
{
	if(file)
	{
		fclose(file);
		file = nullptr;
	}
	entries.clear();
	offset = 0;

	file = fopen(path.string().c_str(), "wb");
	return file != nullptr;
}



void ZipWriter::WriteLE(uint64_t value, size_t width)
{
	unsigned char bytes[8];
	for(size_t i = 0; i < width; ++i)
		bytes[i] = static_cast<unsigned char>((value >> (8 * i)) & 0xFF);
	fwrite(bytes, 1, width, file);
	offset += width;
}



bool ZipWriter::Deflate(const string &data, vector<unsigned char> &out)
{
	if(data.empty())
	{
		out.clear();
		return true;
	}

	z_stream stream;
	memset(&stream, 0, sizeof(stream));
	if(InitDeflate(stream) != Z_OK)
		return false;

	uLong bound = compressBound(static_cast<uLong>(data.size()));
	out.resize(bound);
	stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
	stream.avail_in = static_cast<uInt>(data.size());
	stream.next_out = out.data();
	stream.avail_out = static_cast<uInt>(out.size());

	bool ok = deflate(&stream, Z_FINISH) == Z_STREAM_END;
	out.resize(out.size() - stream.avail_out);
	deflateEnd(&stream);

	return ok && out.size() <= 0xFFFFFFFFull;
}



void ZipWriter::Add(const string &name, const string &data)
{
	if(!file || name.empty())
		return;

	Entry entry;
	entry.name = name;
	entry.uncompressed = static_cast<uint32_t>(data.size());
	entry.crc = crc32(crc32(0, nullptr, 0),
		reinterpret_cast<const Bytef *>(data.data()), static_cast<uInt>(data.size()));

	vector<unsigned char> compressed;
	if(!Deflate(data, compressed))
		return;
	entry.compressed = static_cast<uint32_t>(compressed.size());
	entry.localHeader = offset;

	// Local file header. The extra field is empty, so the entry's data starts
	// right after the file name, as the reader's DataOffset expects.
	WriteLE(SIG_LOCAL, 4);
	WriteLE(VERSION_NEEDED, 2);
	WriteLE(0, 2); // general purpose flags
	WriteLE(8, 2); // method: deflate
	WriteLE(0, 2); // modification time
	WriteLE(0x21, 2); // modification date (1980-01-01)
	WriteLE(entry.crc, 4);
	WriteLE(entry.compressed, 4);
	WriteLE(entry.uncompressed, 4);
	WriteLE(name.size(), 2);
	WriteLE(0, 2); // extra field length
	fwrite(name.data(), 1, name.size(), file);
	offset += name.size();

	if(!compressed.empty())
	{
		fwrite(compressed.data(), 1, compressed.size(), file);
		offset += compressed.size();
	}

	entries.push_back(std::move(entry));
}



bool ZipWriter::Finish()
{
	if(!file)
		return false;

	const uint64_t centralOffset = offset;
	for(const Entry &entry : entries)
	{
		WriteLE(SIG_CENTRAL, 4);
		WriteLE(VERSION_NEEDED, 2); // version made by
		WriteLE(VERSION_NEEDED, 2); // version needed
		WriteLE(0, 2); // general purpose flags
		WriteLE(8, 2); // method: deflate
		WriteLE(0, 2); // modification time
		WriteLE(0x21, 2); // modification date
		WriteLE(entry.crc, 4);
		WriteLE(entry.compressed, 4);
		WriteLE(entry.uncompressed, 4);
		WriteLE(entry.name.size(), 2);
		WriteLE(0, 2); // extra field length
		WriteLE(0, 2); // comment length
		WriteLE(0, 2); // disk number start
		WriteLE(0, 2); // internal attributes
		WriteLE(0, 4); // external attributes
		WriteLE(entry.localHeader, 4);
		fwrite(entry.name.data(), 1, entry.name.size(), file);
		offset += entry.name.size();
	}
	const uint64_t centralSize = offset - centralOffset;

	// End of central directory. No comment, so the reader finds the record
	// exactly at the end of the file.
	WriteLE(SIG_EOCD, 4);
	WriteLE(0, 2); // disk number
	WriteLE(0, 2); // disk with the central directory
	WriteLE(entries.size(), 2);
	WriteLE(entries.size(), 2);
	WriteLE(centralSize, 4);
	WriteLE(centralOffset, 4);
	WriteLE(0, 2); // comment length

	bool ok = fflush(file) == 0 && fclose(file) == 0;
	file = nullptr;
	return ok;
}



void ZipWriter::Abort()
{
	if(file)
	{
		fclose(file);
		file = nullptr;
	}
}
