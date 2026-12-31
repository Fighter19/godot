/**************************************************************************/
/*  dir_access_psp.cpp                                                    */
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

#include "dir_access_psp.h"

#include "os_psp.h"

#include <pspiofilemgr.h>

String DirAccessPSP::_absolute(const String &p_path) const {
	String path = p_path;
	if (path.is_relative_path()) {
		path = current_dir.path_join(path);
	}
	return OS_PSP::absolute_path(fix_path(path));
}

Error DirAccessPSP::list_dir_begin() {
	list_dir_end();
	dir = sceIoDopen(current_dir.utf8().get_data());
	if (dir < 0) {
		dir = -1;
		return ERR_CANT_OPEN;
	}
	return OK;
}

String DirAccessPSP::get_next() {
	if (dir < 0) {
		return "";
	}
	SceIoDirent entry;
	// The kernel reads d_private: it must be null.
	memset(&entry, 0, sizeof(entry));
	if (sceIoDread(dir, &entry) <= 0) {
		list_dir_end();
		return "";
	}
	current_dir_flag = FIO_S_ISDIR(entry.d_stat.st_mode);
	return String::utf8(entry.d_name);
}

void DirAccessPSP::list_dir_end() {
	if (dir >= 0) {
		sceIoDclose(dir);
		dir = -1;
	}
	current_dir_flag = false;
}

String DirAccessPSP::get_drive(int p_drive) {
	const String base = OS_PSP::get_base_path();
	return base.substr(0, base.find_char(':') + 1);
}

Error DirAccessPSP::change_dir(String p_dir) {
	const String path = _absolute(p_dir);
	SceIoStat st = {};
	// A drive root ("ms0:/") has no stat entry.
	if (!path.ends_with(":/") && (sceIoGetstat(path.utf8().get_data(), &st) < 0 || !FIO_S_ISDIR(st.st_mode))) {
		return ERR_INVALID_PARAMETER;
	}
	current_dir = path;
	return OK;
}

String DirAccessPSP::get_current_dir(bool p_include_drive) const {
	const String base = _get_root_path();
	if (!base.is_empty()) {
		const String bd = current_dir.replace_first(base, "");
		return _get_root_string() + (bd.begins_with("/") ? bd.substr(1) : bd);
	}
	return current_dir;
}

Error DirAccessPSP::make_dir(String p_dir) {
	const String path = _absolute(p_dir);
	SceIoStat st = {};
	if (sceIoGetstat(path.utf8().get_data(), &st) >= 0) {
		return ERR_ALREADY_EXISTS;
	}
	return sceIoMkdir(path.utf8().get_data(), 0777) >= 0 ? OK : ERR_CANT_CREATE;
}

bool DirAccessPSP::file_exists(String p_file) {
	SceIoStat st = {};
	return sceIoGetstat(_absolute(p_file).utf8().get_data(), &st) >= 0 && FIO_S_ISREG(st.st_mode);
}

bool DirAccessPSP::dir_exists(String p_dir) {
	const String path = _absolute(p_dir);
	if (path.ends_with(":/")) {
		return true;
	}
	SceIoStat st = {};
	return sceIoGetstat(path.utf8().get_data(), &st) >= 0 && FIO_S_ISDIR(st.st_mode);
}

uint64_t DirAccessPSP::get_space_left() {
	struct {
		uint32_t max_clusters, free_clusters, max_sectors, sector_size, sector_count;
	} info = {};
	void *info_ptr = &info;
	const String drive = get_drive(0);
	if (sceIoDevctl(drive.utf8().get_data(), 0x02425818, &info_ptr, sizeof(info_ptr), nullptr, 0) < 0) {
		return 0;
	}
	return (uint64_t)info.free_clusters * info.sector_count * info.sector_size;
}

Error DirAccessPSP::rename(String p_from, String p_to) {
	const String from = _absolute(p_from);
	const String to = _absolute(p_to);
	// Unlike POSIX, sceIoRename fails if the target exists.
	sceIoRemove(to.utf8().get_data());
	return sceIoRename(from.utf8().get_data(), to.utf8().get_data()) >= 0 ? OK : FAILED;
}

Error DirAccessPSP::remove(String p_name) {
	const CharString path = _absolute(p_name).utf8();
	SceIoStat st = {};
	if (sceIoGetstat(path.get_data(), &st) < 0) {
		return FAILED;
	}
	const int result = FIO_S_ISDIR(st.st_mode) ? sceIoRmdir(path.get_data()) : sceIoRemove(path.get_data());
	return result >= 0 ? OK : FAILED;
}

DirAccessPSP::DirAccessPSP() {
	current_dir = OS_PSP::get_base_path();
}

DirAccessPSP::~DirAccessPSP() {
	list_dir_end();
}
