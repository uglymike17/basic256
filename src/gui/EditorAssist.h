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

#ifndef __EDITORASSIST_H
#define __EDITORASSIST_H

#include <QObject>

// The Preferences switches for the editor's help while typing, read once and
// kept here so a key press does not have to open the settings. Preferences
// calls reload() after saving; the editors follow changed().
//
//   autoComplete - the completion list opens by itself (Ctrl+Space always works)
//   hints        - parameter hints while typing a call, and hover tips
//                  (Ctrl+Shift+Space always works)
//   liveCheck    - the program is checked and its problems underlined
class EditorAssist : public QObject {
	Q_OBJECT

public:
	static EditorAssist &instance();

	bool autoComplete() const { return m_autoComplete; }
	bool hints() const { return m_hints; }
	bool liveCheck() const { return m_liveCheck; }

	// read the settings again and tell the editors
	void reload();

signals:
	void changed();

private:
	EditorAssist();
	bool m_autoComplete = true;
	bool m_hints = true;
	bool m_liveCheck = true;
};

#endif	// __EDITORASSIST_H
