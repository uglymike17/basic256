/**
 **  This program is free software: you can redistribute it and/or modify
 **  it under the terms of the GNU General Public License as published by
 **  the Free Software Foundation, either version 3 of the License, or
 **  (at your option) any later version.
 **
 **  This program is distributed in the hope that it will be useful,
 **  but WITHOUT ANY WARRANTY; without even the implied warranty of
 **  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 **  GNU General Public License for more details.
 **
 **  You should have received a copy of the GNU General Public License
 **  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 **/

#ifndef __PROJECTFILEOPS_H
#define __PROJECTFILEOPS_H

#include <QString>

// What the Project window does to the files of a project, in one place and
// without a single dialog, so the rules (names, case, the trash) are the same
// for every menu item and drop, and can be tested on their own.
//
// QtCore only.
namespace ProjectFileOps {

	// What a file is, by its extension: the Project window's icons, its
	// double-click and where Add Existing Files puts a file all ask this.
	// Text is md, txt, csv, json, ini and xml, or any extension whose MIME
	// type is a kind of text/plain.
	enum class Kind { Folder, Program, Image, Sound, Text, Other };
	Kind kindOf(const QString &path);

}

#endif	// __PROJECTFILEOPS_H
