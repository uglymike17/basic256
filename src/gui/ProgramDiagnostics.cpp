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

#include <algorithm>

#include <QCoreApplication>
#include <QFileInfo>
#include <QHash>
#include <QTextDocument>

#include "CodeTokenizer.h"
#include "EditorAssist.h"
#include "LanguageMetadata.h"
#include "ProgramDiagnostics.h"

namespace {

// how long typing has to pause before the program is checked again
const int CHECK_DELAY_MS = 700;

inline QString tr(const char *s) {
	return QCoreApplication::translate("CodeDiagnostics", s);
}

inline bool isToken(const CodeToken &t, const char *token) {
	return t.entry && t.entry->token == QLatin1String(token);
}

// the line's text without its leading and trailing blanks, as a range
void wholeLine(const QString &line, Diagnostic &d) {
	int a = 0, b = line.size();
	while (a < b && line.at(a).isSpace()) a++;
	while (b > a && line.at(b - 1).isSpace()) b--;
	d.start = a;
	d.length = b - a;
}

// the line with string contents blanked and any comment cut off
QString maskLine(const QString &line, const QVector<CodeToken> &tokens) {
	QString m = line;
	for (const CodeToken &t : tokens) {
		if (t.type == CodeToken::String) {
			for (int k = t.start + 1; k < t.start + t.length - 1; k++) m[k] = QLatin1Char('_');
		} else if (t.type == CodeToken::Comment) {
			m.truncate(t.start);
			break;
		}
	}
	return m;
}

// arguments between the bracket at open and its partner: -1 when the line
// ends first (still being typed)
int countArgs(const QString &m, int open) {
	int depth = 0, commas = 0;
	bool any = false;
	for (int i = open; i < m.size(); i++) {
		const QChar c = m.at(i);
		if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{')) {
			depth++;
			if (depth > 1) any = true;
		} else if (c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')) {
			depth--;
			if (depth == 0) return any ? commas + 1 : 0;
		} else if (depth == 1) {
			if (c == QLatin1Char(',')) commas++;
			else if (!c.isSpace()) any = true;
		}
	}
	return -1;
}

QString argsText(int n) {
	return n == 1 ? tr("1 argument") : tr("%1 arguments").arg(n);
}

}

QVector<Diagnostic> CodeDiagnostics::fromCompile(const QVector<CompileMessage> &messages, const QStringList &lines) {
	QVector<Diagnostic> out;
	for (const CompileMessage &m : messages) {
		Diagnostic d;
		d.error = m.error;
		if (m.file.isEmpty()) {
			d.line = qBound(1, m.line, qMax(1, lines.size()));
			d.text = m.text;
			const QString line = lines.value(d.line - 1);
			// the parser counts UTF-8 bytes up to the end of the token it stopped at
			const int col = QString::fromUtf8(line.toUtf8().left(m.byteColumn)).size();
			const CodeToken t = col > 0 ? CodeTokenizer::tokenAt(line, col) : CodeToken{CodeToken::Identifier, 0, 0, nullptr};
			if (m.error && t.length > 0 && t.start < col && col <= t.start + t.length) {
				d.start = t.start;
				d.length = t.length;
			} else if (m.error && col > 0 && col <= line.size() && !line.at(col - 1).isSpace()) {
				d.start = col - 1;
				d.length = 1;
			} else {
				wholeLine(line, d);
			}
		} else {
			// on the INCLUDE line that brings the file in
			const QString name = QFileInfo(m.file).fileName();
			d.line = 1;
			for (int i = 0; i < lines.size(); i++) {
				const QVector<CodeToken> tokens = CodeTokenizer::tokenize(lines.at(i));
				if (tokens.size() >= 2 && isToken(tokens.at(0), "B256INCLUDE") && tokens.at(1).type == CodeToken::String
						&& QFileInfo(lines.at(i).mid(tokens.at(1).start + 1, tokens.at(1).length - 2)).fileName()
							.compare(name, Qt::CaseInsensitive) == 0) {
					d.line = i + 1;
					break;
				}
			}
			d.text = tr("In included file '%1', line %2: %3").arg(m.file).arg(m.line).arg(m.text);
			wholeLine(lines.value(d.line - 1), d);
		}
		out.append(d);
	}
	return out;
}

QVector<Diagnostic> CodeDiagnostics::checkNames(const QStringList &lines, const QVector<ProgramSymbol> &symbols) {
	QHash<QString, const ProgramSymbol *> labels, functions, subroutines;
	QSet<QString> included, types;
	for (const ProgramSymbol &s : symbols) {
		const QString k = s.name.toLower();
		if (s.kind == ProgramSymbol::RecordType) types.insert(k);
		if (s.kind == ProgramSymbol::Label) labels.insert(k, &s);
		else if (s.kind == ProgramSymbol::Function) functions.insert(k, &s);
		else if (s.kind == ProgramSymbol::Subroutine) subroutines.insert(k, &s);
		if (!s.file.isEmpty()) included.insert(QFileInfo(s.file).fileName().toLower());
	}

	QVector<Diagnostic> out;
	for (int li = 0; li < lines.size(); li++) {
		const QString &line = lines.at(li);
		const QVector<CodeToken> tokens = CodeTokenizer::tokenize(line);
		const QString m = maskLine(line, tokens);
		auto add = [&](const CodeToken &t, const QString &text) {
			Diagnostic d;
			d.line = li + 1;
			d.start = t.start;
			d.length = t.length;
			d.text = text;
			out.append(d);
		};
		auto checkCount = [&](const CodeToken &t, const ProgramSymbol &s, int open) {
			const int n = countArgs(m, open);
			if (n >= 0 && n != s.params.size()) {
				add(t, tr("%1 takes %2, not %3").arg(s.name, argsText(s.params.size())).arg(n));
			}
		};

		for (int k = 0; k < tokens.size(); k++) {
			const CodeToken &t = tokens.at(k);
			if (t.type == CodeToken::Comment) break;
			const CodeToken *next = k + 1 < tokens.size() ? &tokens.at(k + 1) : nullptr;
			const bool nextIsName = next && (next->type == CodeToken::Identifier || next->type == CodeToken::Module);
			const QString nextName = nextIsName ? line.mid(next->start, next->length) : QString();

			if (isToken(t, "B256GOTO") || isToken(t, "B256GOSUB")) {
				if (nextIsName && !labels.contains(nextName.toLower()))
					add(*next, tr("There is no label called %1").arg(nextName));
				k++;
			} else if (isToken(t, "B256ONERROR")) {
				if (nextIsName && !labels.contains(nextName.toLower()) && !subroutines.contains(nextName.toLower()))
					add(*next, tr("There is no label or subroutine called %1").arg(nextName));
				k++;
			} else if (isToken(t, "B256CALL")) {
				if (nextIsName) {
					const QString key = nextName.toLower();
					const int open = m.indexOf(QLatin1Char('('), next->start + next->length);
					if (subroutines.contains(key)) {
						if (open >= 0 && m.mid(next->start + next->length, open - next->start - next->length).trimmed().isEmpty())
							checkCount(*next, *subroutines.value(key), open);
					} else if (functions.contains(key)) {
						add(*next, tr("%1 is a function: use its value in an expression instead of CALL").arg(nextName));
					} else if (next->type == CodeToken::Module && next->entry) {
						add(*next, tr("%1 comes from %2: add INCLUDE \"%2\"").arg(nextName, next->entry->module));
					} else {
						add(*next, tr("There is no subroutine called %1").arg(nextName));
					}
				}
				k++;
			} else if (isToken(t, "B256FUNCTION") || isToken(t, "B256SUBROUTINE")
					|| isToken(t, "B256DIM") || isToken(t, "B256REDIM")) {
				k++;		// the name being defined, or the array: DIM a(10) is an old way of DIM a[10]
			} else if ((t.type == CodeToken::Identifier || t.type == CodeToken::Module)
					&& t.start + t.length < m.size() && m.at(t.start + t.length) == QLatin1Char('(')) {
				const QString name = line.mid(t.start, t.length);
				const QString key = name.toLower();
				const int open = t.start + t.length;
				if (functions.contains(key)) {
					checkCount(t, *functions.value(key), open);
				} else if (types.contains(key)) {
					// Type(): a fresh record (arguments are the parser's to refuse)
				} else if (subroutines.contains(key)) {
					add(t, tr("%1 is a subroutine: run it with CALL %1(...)").arg(name));
				} else if (t.type == CodeToken::Module && t.entry) {
					if (!included.contains(t.entry->module.toLower()))
						add(t, tr("%1 comes from %2: add INCLUDE \"%2\"").arg(name, t.entry->module));
				} else {
					add(t, tr("There is no function called %1").arg(name));
				}
			}
		}
	}
	return out;
}

ProgramDiagnostics::ProgramDiagnostics(QTextDocument *doc, ProgramSymbols *symbols, QObject *parent)
	: QObject(parent), m_doc(doc), m_symbols(symbols) {
	m_timer.setSingleShot(true);
	m_timer.setInterval(CHECK_DELAY_MS);
	connect(&m_timer, &QTimer::timeout, this, &ProgramDiagnostics::refresh);
	connect(doc, &QTextDocument::contentsChanged, this, &ProgramDiagnostics::schedule);
	// switched on or off in Preferences
	connect(&EditorAssist::instance(), &EditorAssist::changed, this, &ProgramDiagnostics::refresh);
	schedule();
}

void ProgramDiagnostics::schedule() {
	m_timer.start();
}

void ProgramDiagnostics::refresh() {
	m_timer.stop();
	if (!EditorAssist::instance().liveCheck()) {
		if (!m_diagnostics.isEmpty()) {
			m_diagnostics.clear();
			emit updated();
		}
		return;
	}
	const QString text = m_doc->toPlainText();
	const QStringList lines = text.split(QLatin1Char('\n'));
	m_symbols->refresh();

	// while a program runs or is being debugged the parser is its, and the
	// editor is read-only anyway: keep what the last check said
	if (m_allowed && !m_allowed()) return;

	QVector<Diagnostic> found;
	if (!text.trimmed().isEmpty()) {
		const QString folder = m_folderOf ? m_folderOf() : QString();
		const QString source = m_sourceOf ? m_sourceOf() : QString();
		found = CodeDiagnostics::fromCompile(ProgramCheck::compile(text, folder, source), lines);
		// the parser stops at its first error, so the name checks find the
		// rest - but on a line the parser complains about, its word is enough
		QSet<int> parserLines;
		for (const Diagnostic &d : found) parserLines.insert(d.line);
		for (const Diagnostic &d : CodeDiagnostics::checkNames(lines, m_symbols->symbols())) {
			if (!parserLines.contains(d.line)) found.append(d);
		}
	}
	std::stable_sort(found.begin(), found.end(), [](const Diagnostic &a, const Diagnostic &b) {
		return a.line < b.line || (a.line == b.line && a.start < b.start);
	});
	m_diagnostics = found;
	emit updated();
}

const Diagnostic *ProgramDiagnostics::at(int line, int column) const {
	for (const Diagnostic &d : m_diagnostics) {
		if (d.line == line && column >= d.start && column <= d.start + d.length) return &d;
	}
	return nullptr;
}

const Diagnostic *ProgramDiagnostics::onLine(int line) const {
	for (const Diagnostic &d : m_diagnostics) {
		if (d.line == line) return &d;
	}
	return nullptr;
}
