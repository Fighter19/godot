/**************************************************************************/
/*  file_access_psp.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "file_access_psp.h"

#include "os_psp.h"

#include <malloc.h>
#include <cstring>
#include <psputils.h>
#include <pspthreadman.h>
#include <pspiofilemgr.h>

static struct Prefetch {
	char path[280] = {};
	uint8_t *data = nullptr;
	uint32_t size = 0;
	volatile uint32_t ready = 0; // Bytes at data that are valid.
	volatile bool stop = false;
	int thread = -1;
} prefetch;

static int prefetch_thread(SceSize, void *) {
	// Small enough that the main thread never waits long for a read of its own.
	static constexpr uint32_t STEP = 32 * 1024;
	const int file = sceIoOpen(prefetch.path, PSP_O_RDONLY, 0);
	while (file >= 0 && !prefetch.stop && prefetch.ready < prefetch.size) {
		const int n = sceIoRead(file, prefetch.data + prefetch.ready, MIN(STEP, prefetch.size - prefetch.ready));
		if (n <= 0) {
			break; // The console was suspended, for example. The rest is read when it is needed.
		}
		prefetch.ready = prefetch.ready + n;
	}
	if (file >= 0) {
		sceIoClose(file);
	}
	return 0;
}

void FileAccessPSP::start_prefetch(const char *p_path, uint32_t p_min_free) {
	SceIoStat st = {};
	if (sceIoGetstat(p_path, &st) < 0 || st.st_size <= 0 || (uint64_t)st.st_size > 64 * 1024 * 1024) {
		return;
	}
	const uint32_t size = (uint32_t)st.st_size;
	void *probe = memalign(64, size + p_min_free);
	if (!probe) {
		return; // A PSP-1000, or a large game.
	}
	::free(probe);
	prefetch.data = (uint8_t *)memalign(64, (size + 63) & ~63);
	if (!prefetch.data) {
		return;
	}
	// The reads bypass the CPU's cache, which must not write over them later.
	sceKernelDcacheWritebackInvalidateRange(prefetch.data, (size + 63) & ~63);
	strncpy(prefetch.path, p_path, sizeof(prefetch.path) - 1);
	prefetch.size = size;
	// Above the main thread (32), it mostly waits for the Memory Stick.
	prefetch.thread = sceKernelCreateThread("godot prefetch", prefetch_thread, 0x18, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	if (prefetch.thread < 0 || sceKernelStartThread(prefetch.thread, 0, nullptr) < 0) {
		stop_prefetch();
	}
}

bool FileAccessPSP::stop_prefetch() {
	if (!prefetch.data) {
		return false;
	}
	prefetch.stop = true;
	if (prefetch.thread >= 0) {
		sceKernelWaitThreadEnd(prefetch.thread, nullptr);
		sceKernelDeleteThread(prefetch.thread);
		prefetch.thread = -1;
	}
	prefetch.ready = 0;
	::free(prefetch.data);
	prefetch.data = nullptr;
	return true;
}

bool FileAccessPSP::_seek_fd(int64_t p_position) const {
	if (fd_position == p_position) {
		return true;
	}
	// The 32-bit seek is a cheaper kernel call, and FAT files on the PSP stay below 4 GiB.
	int result = sceIoLseek32(fd, (int)p_position, PSP_SEEK_SET);
	if (result < 0) {
		last_error = FAILED;
		return false;
	}
	fd_position = p_position;
	return true;
}

int FileAccessPSP::_read(uint8_t *p_dst, uint32_t p_size) const {
	if (prefetched) {
		const uint32_t size = MIN((uint64_t)p_size, length - position);
		if (prefetch.data && position + size <= prefetch.ready) {
			memcpy(p_dst, prefetch.data + position, size);
			fd_position = position; // As if it had been read from there.
			return size;
		}
		if (fd < 0) {
			fd = sceIoOpen(path.utf8().get_data(), PSP_O_RDONLY, 0777);
		}
		fd_position = -1;
	}
	int result = _seek_fd(position) ? sceIoRead(fd, p_dst, p_size) : -1;
	if (result < 0) {
		// Suspending the console invalidates open files, even if it resumes right away. The
		// game's PCK stays open all the time: open the file again and retry once.
		const int new_fd = sceIoOpen(path.utf8().get_data(), (flags & WRITE) ? PSP_O_RDWR : PSP_O_RDONLY, 0777);
		if (new_fd < 0) {
			return result;
		}
		sceIoClose(fd);
		fd = new_fd;
		fd_position = 0;
		last_error = OK;
		result = _seek_fd(position) ? sceIoRead(fd, p_dst, p_size) : -1;
	}
	return result;
}

bool FileAccessPSP::_flush_buffer() const {
	if (!buffer_dirty) {
		return true;
	}
	buffer_dirty = false;
	const uint32_t size = buffer_size;
	buffer_size = 0;
	if (!_seek_fd(buffer_start) || sceIoWrite(fd, buffer, size) != (int)size) {
		last_error = ERR_FILE_CANT_WRITE;
		fd_position = -1;
		return false;
	}
	fd_position += size;
	return true;
}

Error FileAccessPSP::open_internal(const String &p_path, int p_mode_flags) {
	_close();

	path_src = p_path;
	path = OS_PSP::absolute_path(fix_path(p_path));

	int io_flags;
	switch (p_mode_flags) {
		case READ:
			io_flags = PSP_O_RDONLY;
			break;
		case WRITE:
			io_flags = PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC;
			break;
		case READ_WRITE:
			io_flags = PSP_O_RDWR;
			break;
		case WRITE_READ:
			io_flags = PSP_O_RDWR | PSP_O_CREAT | PSP_O_TRUNC;
			break;
		default:
			return ERR_INVALID_PARAMETER;
	}

	const CharString cs = path.utf8();
	if (p_mode_flags == READ && prefetch.data && strcmp(cs.get_data(), prefetch.path) == 0) {
		prefetched = true;
		flags = p_mode_flags;
		length = prefetch.size;
		position = 0;
		fd_position = -1;
		buffer_start = 0;
		buffer_size = 0;
		buffer_dirty = false;
		eof = false;
		last_error = OK;
		return OK;
	}
	SceIoStat st = {};
	const bool exists = sceIoGetstat(cs.get_data(), &st) >= 0;
	if (exists && FIO_S_ISDIR(st.st_mode)) {
		last_error = ERR_FILE_CANT_OPEN;
		return last_error;
	}
	if (!exists && !(io_flags & PSP_O_CREAT)) {
		last_error = ERR_FILE_NOT_FOUND;
		return last_error;
	}

	fd = sceIoOpen(cs.get_data(), io_flags, 0777);
	if (fd < 0) {
		fd = -1;
		last_error = ERR_FILE_CANT_OPEN;
		return last_error;
	}

	flags = p_mode_flags;
	length = (io_flags & PSP_O_TRUNC) ? 0 : (uint64_t)st.st_size;
	position = 0;
	fd_position = 0;
	buffer_start = 0;
	buffer_size = 0;
	buffer_dirty = false;
	eof = false;
	last_error = OK;
	return OK;
}

void FileAccessPSP::_close() {
	prefetched = false;
	if (fd >= 0) {
		_flush_buffer();
		sceIoClose(fd);
		fd = -1;
	}
	if (buffer) {
		memfree(buffer);
		buffer = nullptr;
	}
}

void FileAccessPSP::seek(uint64_t p_position) {
	ERR_FAIL_COND_MSG(!is_open(), "File must be opened before use.");
	position = p_position;
	eof = false;
}

void FileAccessPSP::seek_end(int64_t p_position) {
	ERR_FAIL_COND_MSG(!is_open(), "File must be opened before use.");
	position = MAX((int64_t)0, (int64_t)length + p_position);
	eof = false;
}

uint64_t FileAccessPSP::get_buffer(uint8_t *p_dst, uint64_t p_length) const {
	ERR_FAIL_COND_V_MSG(!is_open(), -1, "File must be opened before use.");
	ERR_FAIL_COND_V(!p_dst && p_length > 0, -1);

	if (buffer_dirty && !_flush_buffer()) {
		return 0;
	}

	last_error = OK;
	uint32_t done = 0;
	const uint32_t wanted = (uint32_t)p_length;
	while (done < wanted) {
		if (position >= buffer_start && position < buffer_start + buffer_size) {
			const uint32_t offset = position - buffer_start;
			const uint32_t n = MIN(wanted - done, buffer_size - offset);
			memcpy(p_dst + done, buffer + offset, n);
			done += n;
			position += n;
			continue;
		}
		if (position >= length) {
			break;
		}
		const uint32_t left = wanted - done;
		if (left >= BUFFER_SIZE) {
			// Large reads skip the buffer.
			const int n = _read(p_dst + done, left);
			if (n <= 0) {
				last_error = n < 0 ? ERR_FILE_CANT_READ : last_error;
				fd_position = -1;
				break;
			}
			fd_position += n;
			position += n;
			done += n;
			continue;
		}
		if (!buffer) {
			buffer = (uint8_t *)memalloc(BUFFER_SIZE);
		}
		const int n = _read(buffer, BUFFER_SIZE);
		buffer_size = 0;
		if (n <= 0) {
			last_error = n < 0 ? ERR_FILE_CANT_READ : last_error;
			fd_position = -1;
			break;
		}
		fd_position += n;
		buffer_start = position;
		buffer_size = n;
	}
	if (done < wanted) {
		eof = true;
		if (last_error == OK) {
			last_error = ERR_FILE_EOF;
		}
	}
	return done;
}

Error FileAccessPSP::resize(int64_t p_length) {
	ERR_FAIL_COND_V_MSG(!is_open(), FAILED, "File must be opened before use.");
	// sceIo has no truncate for an open file.
	return ERR_UNAVAILABLE;
}

void FileAccessPSP::flush() {
	ERR_FAIL_COND_MSG(!is_open(), "File must be opened before use.");
	_flush_buffer();
}

bool FileAccessPSP::store_buffer(const uint8_t *p_src, uint64_t p_length) {
	ERR_FAIL_COND_V_MSG(!is_open(), false, "File must be opened before use.");
	ERR_FAIL_COND_V(!p_src && p_length > 0, false);
	ERR_FAIL_COND_V_MSG(!(flags & WRITE), false, "File was not opened for writing.");

	const bool appends = buffer_dirty && position == buffer_start + buffer_size && buffer_size + p_length <= BUFFER_SIZE;
	if (!appends) {
		if (!_flush_buffer()) {
			return false;
		}
		buffer_size = 0; // Read-ahead data may be overwritten.
		if (p_length >= BUFFER_SIZE) {
			if (!_seek_fd(position) || sceIoWrite(fd, p_src, p_length) != (int)p_length) {
				last_error = ERR_FILE_CANT_WRITE;
				fd_position = -1;
				return false;
			}
			fd_position += p_length;
			position += p_length;
			length = MAX(length, position);
			return true;
		}
		if (!buffer) {
			buffer = (uint8_t *)memalloc(BUFFER_SIZE);
		}
		buffer_start = position;
		buffer_dirty = true;
	}
	memcpy(buffer + buffer_size, p_src, p_length);
	buffer_size += p_length;
	position += p_length;
	length = MAX(length, position);
	return true;
}

bool FileAccessPSP::file_exists(const String &p_path) {
	SceIoStat st = {};
	return sceIoGetstat(OS_PSP::absolute_path(fix_path(p_path)).utf8().get_data(), &st) >= 0 && FIO_S_ISREG(st.st_mode);
}

uint64_t FileAccessPSP::_get_modified_time(const String &p_file) {
	SceIoStat st = {};
	if (sceIoGetstat(OS_PSP::absolute_path(fix_path(p_file)).utf8().get_data(), &st) < 0) {
		return 0;
	}
	return OS_PSP::to_unix_time(st.sce_st_mtime);
}

uint64_t FileAccessPSP::_get_access_time(const String &p_file) {
	SceIoStat st = {};
	if (sceIoGetstat(OS_PSP::absolute_path(fix_path(p_file)).utf8().get_data(), &st) < 0) {
		return 0;
	}
	return OS_PSP::to_unix_time(st.sce_st_atime);
}

int64_t FileAccessPSP::_get_size(const String &p_file) {
	SceIoStat st = {};
	if (sceIoGetstat(OS_PSP::absolute_path(fix_path(p_file)).utf8().get_data(), &st) < 0) {
		return -1;
	}
	return st.st_size;
}
