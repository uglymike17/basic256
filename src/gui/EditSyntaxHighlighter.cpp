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

#include <QTextDocument>

#include "CodeTokenizer.h"
#include "EditSyntaxHighlighter.h"
#include "EditorTheme.h"

EditSyntaxHighlighter::EditSyntaxHighlighter(QTextDocument *parent)
	: 	QSyntaxHighlighter(parent) {
	initFormats();
}

void EditSyntaxHighlighter::applyTheme() {
	initFormats();
	rehighlight();
}

void EditSyntaxHighlighter::initFormats() {
	const EditorTheme &theme = EditorTheme::current();

	m_keywordFmt = QTextCharFormat();
	m_keywordFmt.setForeground(theme.keyword);
	m_keywordFmt.setFontWeight(QFont::Bold);

	// a module's functions are words a program brings in with INCLUDE, not
	// the language's own: keyword colour, but not bold
	m_moduleFmt = QTextCharFormat();
	m_moduleFmt.setForeground(theme.keyword);
	m_moduleFmt.setFontItalic(true);

	m_constantFmt = QTextCharFormat();
	m_constantFmt.setForeground(theme.constant);

	m_quoteFmt = QTextCharFormat();
	m_quoteFmt.setForeground(theme.quote);

	m_labelFmt = QTextCharFormat();
	m_labelFmt.setForeground(theme.label);

	m_numberFmt = QTextCharFormat();
	m_numberFmt.setForeground(theme.number);

	m_commentFmt = QTextCharFormat();
	m_commentFmt.setForeground(theme.comment);
	m_commentFmt.setFontItalic(true);
}

void EditSyntaxHighlighter::highlightBlock(const QString &text) {
	// StateTypeBody: the line ends inside TYPE ... END TYPE, so the next
	// line's words are field names (QSyntaxHighlighter rehighlights the
	// lines below whenever the state changes). The breakpoint bit is kept.
	const int previous = previousBlockState();
	const int own = currentBlockState();
	bool typeBody = previous != -1 && (previous & StateTypeBody);
	const QVector<CodeToken> tokens = CodeTokenizer::tokenize(text, &typeBody);
	setCurrentBlockState((own != -1 ? (own & StateBreakpoint) : 0) | (typeBody ? StateTypeBody : 0));
	for (const CodeToken &t : tokens) {
		switch (t.type) {
			case CodeToken::Keyword:	setFormat(t.start, t.length, m_keywordFmt); break;
			case CodeToken::Constant:	setFormat(t.start, t.length, m_constantFmt); break;
			case CodeToken::Module:		setFormat(t.start, t.length, m_moduleFmt); break;
			case CodeToken::Label:		setFormat(t.start, t.length, m_labelFmt); break;
			case CodeToken::Number:		setFormat(t.start, t.length, m_numberFmt); break;
			case CodeToken::String:		setFormat(t.start, t.length, m_quoteFmt); break;
			case CodeToken::Comment:	setFormat(t.start, t.length, m_commentFmt); break;
			case CodeToken::Operator:	break;		// left in the text colour, as always
			case CodeToken::Identifier:	break;
		}
	}
}
