/* ZipFile.h
Copyright (c) 2025 by tibetiroka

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

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>



/// Wrapper around a zip file that provides basic file listing and reading functions.
/// This class supports zips both with and without a top-level directory, as long as
/// the directory's name matches the zip's name. The necessary path translations are
/// performed within this class, and aren't visible to the user.
/// The central directory is indexed in memory when the zip is opened, so reading a
/// file or checking its existence is a hash lookup rather than a directory scan.
/// ZipFiles are not thread safe. A zip file may only be used on one thread at a time.
class ZipFile {
public:
	explicit ZipFile(const std::filesystem::path &zipPath);
	ZipFile(const ZipFile &other) = delete;
	~ZipFile();

	/// Lists files in a directory inside of a zip file.
	/// @param directory The complete file path, including the zip's path.
	/// @param recursive List all files in the subtree, rather than just the top level.
	/// @param directories Whether to list only directories instead of only regular files.
	std::vector<std::filesystem::path> ListFiles(const std::filesystem::path &directory, bool recursive,
		bool directories) const;

	/// Checks whether the given file or directory exists in the zip.
	/// @param filePath The complete file path, including the zip's path.
	bool Exists(const std::filesystem::path &filePath) const;

	/// Reads a file from the zip.
	/// @param filePath The complete file path, including the zip's path.
	std::string ReadFile(const std::filesystem::path &filePath) const;


private:
	/// Translates a global filesystem path to a relative path within the zip file.
	/// @param path The complete file path, including the zip's path.
	std::filesystem::path GetPathInZip(const std::filesystem::path &path) const;
	/// Translates an in-zip relative path to a global filesystem path.
	/// @param path The in-zip path, without the zip's own path.
	std::filesystem::path GetGlobalPath(const std::filesystem::path &path) const;


private:
	/// One central directory record.
	struct Entry {
		/// The entry's path inside the zip; directory entries end with '/'.
		std::string name;
		/// Offset of the entry's local file header.
		uint64_t localHeader = 0;
		/// Compressed and uncompressed data sizes (zip64 values resolved).
		uint64_t compressed = 0;
		uint64_t uncompressed = 0;
		/// Compression method: 0 (stored) or 8 (deflate).
		uint16_t method = 0;
		/// General purpose bit flag (bit 0 marks encryption, which is unsupported).
		uint16_t flags = 0;
	};

	/// Reads the end-of-central-directory record and the central directory, and
	/// fills in the entry list and index. Returns false if the file is not a
	/// readable zip.
	bool ReadCentralDirectory();
	/// The byte offset of an entry's compressed data (past its local file header).
	uint64_t DataOffset(const Entry &entry) const;

private:
	/// The open zip file, kept open for random-access reads.
	std::FILE *file = nullptr;
	/// The path of the zip file in the filesystem
	std::filesystem::path basePath;
	/// The name of the top-level directory inside the zip, or an empty string if it doesn't have such a directory
	std::filesystem::path topLevelDirectory;
	/// All central directory entries, in central directory order.
	std::vector<Entry> entries;
	/// Maps an entry name to its index in the entry list. If a name occurs more
	/// than once, the first occurrence wins (matching the old locator behavior).
	std::unordered_map<std::string, size_t> index;
};