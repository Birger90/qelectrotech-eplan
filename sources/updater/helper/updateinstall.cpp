/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "updateinstall.h"

#include "../../container/miniz/miniz.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace qet_update {

namespace {
	bool fail(std::string *error, const std::string &text)
	{
		if (error) *error = text;
		return false;
	}

	fs::path withSuffix(const fs::path &p, const char *suffix)
	{
		fs::path clean = p;
		if (!clean.has_filename()) clean = clean.parent_path();
		return clean.parent_path() / (clean.filename().string() + suffix);
	}

	void removeAll(const fs::path &p)
	{
		std::error_code ec;
		fs::remove_all(p, ec);
	}

		/// a relative path that stays inside the folder it is put in
	bool safeName(const std::string &name)
	{
		if (name.empty() || name[0] == '/' || name[0] == '\\') return false;
		if (name.size() > 1 && name[1] == ':') return false;
		const fs::path p(name);
		for (const fs::path &part : p)
			if (part == "..") return false;
		return true;
	}
}

fs::path newPath(const Plan &plan) { return withSuffix(plan.target, ".new"); }
fs::path oldPath(const Plan &plan) { return withSuffix(plan.target, ".old"); }

fs::path program(const Plan &plan)
{
	return plan.executable.empty() ? plan.target : plan.target / plan.executable;
}

bool extractZip(const fs::path &zip, const fs::path &dir, std::string *error)
{
	std::ifstream in(zip, std::ios::binary);
	if (!in) return fail(error, "cannot read " + zip.string());
	const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	mz_zip_archive archive{};
	if (!mz_zip_reader_init_mem(&archive, data.data(), data.size(), 0))
		return fail(error, "not a ZIP archive: " + zip.string());

	struct Entry { mz_uint index; std::string name; bool directory; unsigned mode; };
	std::vector<Entry> entries;
	const mz_uint n = mz_zip_reader_get_num_files(&archive);
	for (mz_uint i = 0; i < n; ++i) {
		mz_zip_archive_file_stat st;
		if (!mz_zip_reader_file_stat(&archive, i, &st)) {
			mz_zip_reader_end(&archive);
			return fail(error, "damaged ZIP archive");
		}
		std::string name = st.m_filename;
		for (char &c : name) if (c == '\\') c = '/';
		if (!safeName(name)) {
			mz_zip_reader_end(&archive);
			return fail(error, "the archive has a name outside its folder: " + name);
		}
		entries.push_back({i, name, mz_zip_reader_is_file_a_directory(&archive, i) != 0,
				   unsigned(st.m_external_attr >> 16) & 0777u});
	}
		// one top folder holding everything: left out
	std::string top;
	for (const Entry &e : entries) {
		const std::string first = e.name.substr(0, e.name.find('/'));
		if (e.name.find('/') == std::string::npos && !e.directory) { top.clear(); break; }
		if (top.empty()) top = first;
		else if (top != first) { top.clear(); break; }
	}
	std::error_code ec;
	fs::create_directories(dir, ec);
	if (ec) { mz_zip_reader_end(&archive); return fail(error, "cannot make " + dir.string()); }
	for (const Entry &e : entries) {
		std::string name = e.name;
		if (!top.empty()) name = name.substr(top.size() + 1);
		if (name.empty()) continue;
		const fs::path out = dir / fs::path(name);
		if (e.directory) { fs::create_directories(out, ec); continue; }
		fs::create_directories(out.parent_path(), ec);
		size_t size = 0;
		void *p = mz_zip_reader_extract_to_heap(&archive, e.index, &size, 0);
		if (!p) { mz_zip_reader_end(&archive); return fail(error, "cannot unpack " + e.name); }
		std::ofstream f(out, std::ios::binary | std::ios::trunc);
		f.write(static_cast<const char *>(p), std::streamsize(size));
		mz_free(p);
		if (!f) { mz_zip_reader_end(&archive); return fail(error, "cannot write " + out.string()); }
		f.close();
			// the permissions a Unix archive carries (programs)
		if (e.mode & 0111u)
			fs::permissions(out, fs::perms(e.mode), ec);
	}
	mz_zip_reader_end(&archive);
	return true;
}

bool install(const Plan &plan, std::string *error)
{
	const fs::path fresh = newPath(plan), old = oldPath(plan);
	removeAll(fresh);
	std::error_code ec;

		// 1. the new version next to the old one
	if (plan.kind == "zip") {
		if (!extractZip(plan.package, fresh, error)) { removeAll(fresh); return false; }
	} else if (plan.kind == "file") {
		fs::copy_file(plan.package, fresh, fs::copy_options::overwrite_existing, ec);
		if (ec) { removeAll(fresh); return fail(error, "cannot write " + fresh.string() + ": " + ec.message()); }
		fs::permissions(fresh, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec
				| fs::perms::others_read | fs::perms::others_exec, ec);
	} else {
		return fail(error, "unknown package kind " + plan.kind);
	}
	const fs::path check = plan.kind == "zip" ? fresh / plan.executable : fresh;
	if (!fs::is_regular_file(check)) {
		removeAll(fresh);
		return fail(error, "the update has no " + (plan.executable.empty() ? fresh.filename().string()
										      : plan.executable.string()));
	}

		// 2. old out of the way, new in its place
	removeAll(old);
	fs::rename(plan.target, old, ec);
	if (ec) { removeAll(fresh); return fail(error, "cannot move the installed version aside: " + ec.message()); }
	fs::rename(fresh, plan.target, ec);
	if (ec) {
		std::error_code back;
		fs::rename(old, plan.target, back);
		removeAll(fresh);
		return fail(error, "cannot put the new version in place: " + ec.message());
	}
	return true;
}

bool rollback(const Plan &plan, std::string *error)
{
	const fs::path old = oldPath(plan);
	if (!fs::exists(old)) return fail(error, "no old version to go back to");
	const fs::path failed = withSuffix(plan.target, ".failed");
	removeAll(failed);
	std::error_code ec;
	fs::rename(plan.target, failed, ec);
	if (ec) return fail(error, "cannot move the new version aside: " + ec.message());
	fs::rename(old, plan.target, ec);
	if (ec) return fail(error, "cannot put the old version back: " + ec.message());
	removeAll(failed);
	return true;
}

}
