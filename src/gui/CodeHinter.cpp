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

#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollBar>
#include <QTextDocument>
#include <QTextBlock>
#include <QToolTip>

#include "CodeHinter.h"
#include "CodeHints.h"
#include "EditorAssist.h"
#include "ProgramSymbols.h"

namespace {

// the code in a hint in the editor's own font, the words in the tooltip font
QString inEditorFont(QString html, const QFont &font) {
	return html.replace(QStringLiteral("<code style='white-space:pre'>"),
		QStringLiteral("<code style='white-space:pre; font-family:\"%1\"'>").arg(font.family().toHtmlEscaped()));
}

}

CodeHinter::CodeHinter(QPlainTextEdit *editor, ProgramSymbols *symbols)
	: QObject(editor), m_editor(editor), m_symbols(symbols) {
	m_tip = new QLabel(editor, Qt::ToolTip | Qt::FramelessWindowHint);
	m_tip->setAttribute(Qt::WA_ShowWithoutActivating);
	m_tip->setTextFormat(Qt::RichText);
	m_tip->setPalette(QToolTip::palette());
	m_tip->setForegroundRole(QPalette::ToolTipText);
	m_tip->setBackgroundRole(QPalette::ToolTipBase);
	m_tip->setAutoFillBackground(true);
	m_tip->setFrameStyle(QFrame::Box | QFrame::Plain);
	m_tip->setMargin(4);
	m_tip->setWordWrap(true);
	m_tip->hide();

	connect(editor, &QPlainTextEdit::cursorPositionChanged, this, &CodeHinter::follow);
	connect(editor->verticalScrollBar(), &QScrollBar::valueChanged, this, &CodeHinter::follow);
	connect(editor->horizontalScrollBar(), &QScrollBar::valueChanged, this, &CodeHinter::follow);
	editor->installEventFilter(this);
	editor->viewport()->installEventFilter(this);
}

bool CodeHinter::isShown() const {
	return m_tip->isVisible();
}

void CodeHinter::hide() {
	m_tip->hide();
}

bool CodeHinter::keyPressBefore(QKeyEvent *e) {
	const bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
	if (e->key() == Qt::Key_Space && ctrl && (e->modifiers() & Qt::ShiftModifier)) {
		trigger();
		return true;
	}
	if (e->key() == Qt::Key_Escape && isShown()) {
		hide();
		return true;
	}
	return false;
}

void CodeHinter::keyPressAfter(QKeyEvent *e) {
	const QString t = e->text();
	if (t == QLatin1String("(") || t == QLatin1String(",") || t == QLatin1String(" ")) autoTrigger();
}

void CodeHinter::autoTrigger() {
	if (EditorAssist::instance().hints()) trigger();
}

void CodeHinter::trigger() {
	m_symbols->refresh();
	update();
}

void CodeHinter::follow() {
	if (isShown()) update();
}

bool CodeHinter::update() {
	if (m_editor->isReadOnly() || !m_editor->hasFocus() || m_editor->textCursor().hasSelection()) {
		hide();
		return false;
	}
	const QTextCursor cur = m_editor->textCursor();
	const QTextBlock block = cur.block();
	const CallSite call = CodeHints::callAt(block.text(), cur.positionInBlock());
	const QString html = call.valid
		? CodeHints::signatureHtml(call, m_symbols->visibleAt(block.blockNumber() + 1)) : QString();
	if (html.isEmpty()) {
		hide();
		return false;
	}

	m_tip->setFont(QToolTip::font());
	m_tip->setText(inEditorFont(html, m_editor->font()));
	QTextCursor at(block);
	at.setPosition(block.position() + call.nameStart);
	const QRect r = m_editor->cursorRect(at);
	const QPoint top = m_editor->viewport()->mapToGlobal(r.topLeft());
	const QPoint bottom = m_editor->viewport()->mapToGlobal(r.bottomLeft());
	const QRect screen = m_editor->screen()->availableGeometry();
	// as wide as the longest line needs, wrapping only past half the screen
	QTextDocument measure;
	measure.setDefaultFont(m_tip->font());
	measure.setHtml(m_tip->text());
	const int chrome = 2 * (m_tip->margin() + m_tip->frameWidth()) + 2;
	m_tip->setFixedWidth(qMin(int(measure.idealWidth()) + chrome, qMax(300, screen.width() / 2)));
	m_tip->adjustSize();

	// above the line, so the completion list below it stays clear
	int y = top.y() - m_tip->height() - 2;
	if (y < screen.top()) y = bottom.y() + 4;
	int x = qMin(top.x() - 4, screen.right() - m_tip->width());
	m_tip->move(qMax(screen.left(), x), y);
	m_tip->show();
	m_tip->raise();
	return true;
}

bool CodeHinter::eventFilter(QObject *watched, QEvent *event) {
	if (watched == m_editor && event->type() == QEvent::FocusOut) {
		hide();
	} else if (watched == m_editor->viewport() && event->type() == QEvent::ToolTip) {
		// hover tips belong to the hints switch, but a problem is always explained
		const bool tips = EditorAssist::instance().hints();
		QHelpEvent *he = static_cast<QHelpEvent *>(event);
		const QTextCursor c = m_editor->cursorForPosition(he->pos());
		const QTextBlock block = c.block();
		const int line = block.blockNumber() + 1;
		const QVector<ProgramSymbol> visible = m_symbols->visibleAt(line);
		int start = 0, length = 0;
		// the cursor lands on the nearer edge of a letter: try the one after it, then before
		QString html = tips ? CodeHints::hoverHtml(block.text(), c.positionInBlock(), line, visible, &start, &length) : QString();
		if (tips && html.isEmpty() && c.positionInBlock() > 0)
			html = CodeHints::hoverHtml(block.text(), c.positionInBlock() - 1, line, visible, &start, &length);
		QRect word;
		if (!html.isEmpty()) {
			QTextCursor a(block), b(block);
			a.setPosition(block.position() + start);
			b.setPosition(block.position() + start + length);
			const QRect ra = m_editor->cursorRect(a), rb = m_editor->cursorRect(b);
			word = QRect(ra.topLeft(), QPoint(rb.left(), ra.bottom()));
			// beyond the end of a line the cursor still finds its last word
			if (!word.adjusted(-2, 0, 2, 0).contains(he->pos())) html.clear();
		}
		// a problem the live check found there comes first, wherever on it the mouse is
		QPair<bool, QString> diag;
		const int col = c.positionInBlock();
		if (m_diagnosticAt && col < block.length() - 1) diag = m_diagnosticAt(line, col);
		if (m_diagnosticAt && diag.second.isEmpty() && col > 0) diag = m_diagnosticAt(line, col - 1);
		if (!diag.second.isEmpty()) {
			const QString problem = QStringLiteral("<p style='margin:0; color:%1'><b>%2</b> %3</p>")
				.arg(diag.first ? QStringLiteral("#c62828") : QStringLiteral("#b26a00"),
					(diag.first ? tr("Error:") : tr("Warning:")).toHtmlEscaped(), diag.second.toHtmlEscaped());
			html = html.isEmpty() ? problem : problem + QStringLiteral("<hr>") + html;
			if (!word.adjusted(-2, 0, 2, 0).contains(he->pos())) {
				const QRect rc = m_editor->cursorRect(c);
				word = QRect(rc.left() - 4, rc.top(), 8, rc.height());
			}
		}
		if (html.isEmpty()) {
			QToolTip::hideText();
		} else {
			QToolTip::showText(he->globalPos(), inEditorFont(html, m_editor->font()), m_editor->viewport(), word);
		}
		return true;
	}
	return QObject::eventFilter(watched, event);
}
