/* ZipWriter.h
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

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>



/// A minimal zip archive writer, complementing the ZipFile reader. Entries are
/// deflated (zlib, raw stream) one at a time; the central directory is written
/// by Finish(). The archives it produces are plain zips without a top-level
/// directory and without zip64 (entry sizes must fit 32 bits), which the
/// ZipFile reader handles directly.
class ZipWriter {
public:
	ZipWriter() = default;
	ZipWriter(const ZipWriter &other) = delete;
	ZipWriter &operator=(const ZipWriter &other) = delete;
	~ZipWriter();

	/// Opens the output file. Any previous file at that path is replaced.
	bool Create(const std::filesystem::path &path);

	/// Adds an entry with the given in-archive name (no leading '/' and no
	/// directory entries). The data is compressed and the local file header is
	/// written immediately; the central directory records it for Finish().
	void Add(const std::string &name, const std::string &data);

	/// Writes the central directory and the end-of-central-directory record and
	/// closes the file. Returns false (leaving the file incomplete) if nothing
	/// was written or the file could not be closed.
	bool Finish();

	/// Closes the file without writing the central directory, deleting the
	/// incomplete output.
	void Abort();


private:
	/// One written entry, for the central directory.
	struct Entry {
		std::string name;
		uint32_t crc = 0;
		uint32_t compressed = 0;
		uint32_t uncompressed = 0;
		uint64_t localHeader = 0;
	};


private:
	/// Writes a little-endian value of the given byte width.
	void WriteLE(uint64_t value, size_t width);
	/// Deflates the data (raw stream) into the given buffer. Returns false if
	/// the compressed size does not fit 32 bits.
	bool Deflate(const std::string &data, std::vector<unsigned char> &out);


private:
	std::FILE *file = nullptr;
	std::vector<Entry> entries;
	uint64_t offset = 0;
};
