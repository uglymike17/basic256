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

#ifndef __ASSETPREVIEW_H
#define __ASSETPREVIEW_H

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;

// A picture of the project, opened from the Project window: shown at most
// 480 x 360 (never enlarged), with its name, size in pixels and in KB, and
// buttons to copy its path or write it into the program.
//
// One window, reused: opening another picture replaces this one's. It is
// non-modal (show(), never exec()), so the student can look at it while
// they type.
class AssetPreview : public QDialog {
	Q_OBJECT

public:
	explicit AssetPreview(QWidget *parent = nullptr);

	// absPath: the picture; relPath: its path in the project, as the
	// buttons copy and insert it
	void showImage(const QString &absPath, const QString &relPath);
	// off while a program runs: the editor is read-only then
	void setInsertEnabled(bool enabled);

signals:
	void insertPathRequested(const QString &relPath);

private:
	QLabel *m_image;
	QLabel *m_info;
	QPushButton *m_copyButton;
	QPushButton *m_insertButton;
	QString m_relPath;
};

#endif	// __ASSETPREVIEW_H
