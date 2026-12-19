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

#include <QFileInfo>
#include <QMimeDatabase>
#include <QStringList>

#include "ProjectFileOps.h"

namespace ProjectFileOps {

Kind kindOf(const QString &path) {
	const QFileInfo fi(path);
	if (fi.isDir()) return Kind::Folder;
	const QString ext = fi.suffix().toLower();
	if (ext == QLatin1String("kbs")) return Kind::Program;
	static const QStringList images = { "png", "jpg", "jpeg", "gif", "bmp", "svg", "webp" };
	static const QStringList sounds = { "wav", "mp3", "ogg", "flac", "m4a" };
	static const QStringList texts = { "md", "txt", "csv", "json", "ini", "xml" };
	if (images.contains(ext)) return Kind::Image;
	if (sounds.contains(ext)) return Kind::Sound;
	if (texts.contains(ext)) return Kind::Text;
	if (ext.isEmpty()) return Kind::Other;
	// By the extension only: the tree asks for every row it paints, and
	// reading each file's first bytes for that would make it crawl.
	static const QMimeDatabase db;
	if (db.mimeTypeForFile(fi, QMimeDatabase::MatchExtension).inherits(QStringLiteral("text/plain")))
		return Kind::Text;
	return Kind::Other;
}

}	// namespace ProjectFileOps
