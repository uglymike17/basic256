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

#ifndef __CODEHINTER_H
#define __CODEHINTER_H

#include <functional>

#include <QObject>
#include <QPair>

class QKeyEvent;
class QLabel;
class QPlainTextEdit;
class ProgramSymbols;

// Parameter hints and hover tips for a program editor.
//
// Typing "(" or "," in a call, or a space after a statement that takes
// arguments, shows the way of writing it above the line with the argument
// being typed in bold; it follows the cursor and goes when the cursor leaves
// the call, on Esc, or when the editor loses focus. Ctrl+Shift+Space shows it
// on demand. Resting the mouse on a keyword, constant, function, label or
// variable shows what it is.
class CodeHinter : public QObject {
	Q_OBJECT

public:
	CodeHinter(QPlainTextEdit *editor, ProgramSymbols *symbols);

	// true when the key is the hinter's (the editor must not handle it)
	bool keyPressBefore(QKeyEvent *e);
	// after the editor has handled the key
	void keyPressAfter(QKeyEvent *e);

	// what the live check found at column of line (1-based): (is it an
	// error, its text), text "" when nothing; shown first in a hover tip
	void setDiagnosticProvider(std::function<QPair<bool, QString>(int, int)> provider) { m_diagnosticAt = provider; }

	bool isShown() const;
	void hide();

public slots:
	// show the parameter hint if the cursor is in a call's arguments
	void trigger();
	// the same, unless hints are switched off in Preferences (after an
	// entry was taken from the completion list)
	void autoTrigger();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
	void follow();

private:
	bool update();
	QPlainTextEdit *m_editor;
	ProgramSymbols *m_symbols;
	QLabel *m_tip;
	std::function<QPair<bool, QString>(int, int)> m_diagnosticAt;
};

#endif	// __CODEHINTER_H
