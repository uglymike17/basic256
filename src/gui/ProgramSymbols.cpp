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

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextDocument>

#include "BasicProject.h"
#include "CodeTokenizer.h"
#include "LanguageMetadata.h"
#include "ProgramSymbols.h"

namespace {

// how long typing has to pause before the program is scanned again
const int RESCAN_DELAY_MS = 300;

inline bool isToken(const CodeToken &t, const char *token) {
	return t.entry && t.entry->token == QLatin1String(token);
}

// The line with what is inside strings blanked out and any comment cut off,
// so a ':' ',' '=' or bracket in there is never taken for punctuation.
// Positions still line up with the tokens.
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

// "text" of a line holding nothing but a comment, or a null string
QString commentOnly(const QString &line, const QVector<CodeToken> &tokens) {
	if (tokens.size() != 1 || tokens.at(0).type != CodeToken::Comment) return QString();
	QString c = line.mid(tokens.at(0).start).trimmed();
	if (c.startsWith(QLatin1Char('#'))) c = c.mid(1);
	else c = c.mid(3);		// rem
	c = c.trimmed();
	return c.isNull() ? QStringLiteral("") : c;
}

// first sentence of the comment above a function, without a leading
// "name(args) --" that repeats the definition
QString summaryFrom(const QStringList &comment, const QString &name) {
	QString s;
	for (const QString &c : comment) {
		// separator lines such as #*****, # ------ or # ======
		if (QRegularExpression(QStringLiteral("^[*=\\-\\s]*$")).match(c).hasMatch()) continue;
		s += (s.isEmpty() ? QString() : QStringLiteral(" ")) + c;
	}
	s = s.simplified();
	s.remove(QRegularExpression(QStringLiteral("^") + QRegularExpression::escape(name)
		+ QStringLiteral("\\s*(\\([^)]*\\))?\\s*(--|-|:)\\s*"), QRegularExpression::CaseInsensitiveOption));
	int dot = s.indexOf(QRegularExpression(QStringLiteral("[.!?](\\s|$)")));
	return dot < 0 ? s : s.left(dot + 1);
}

class Scanner {
public:
	Scanner(const QString &file) : m_file(file) {}

	void line(const QString &text, int lineNumber) {
		m_line = lineNumber;
		m_text = text;
		const bool wasTypeBody = m_typeBody;
		m_tokens = CodeTokenizer::tokenize(text, &m_typeBody);
		if (wasTypeBody || m_typeBody) {
			typeLine();
			m_comment.clear();
			return;
		}

		QString comment = commentOnly(text, m_tokens);
		if (!comment.isNull()) {
			m_comment << comment;
			return;
		}
		if (m_tokens.isEmpty()) {
			m_comment.clear();		// a blank line parts a comment from what follows
			return;
		}
		m_masked = maskLine(text, m_tokens);
		m_count = m_tokens.size();
		if (m_tokens.last().type == CodeToken::Comment) m_count--;

		// statements: split at ':' and after THEN / ELSE (one-line IF)
		int start = 0;
		for (int k = 0; k < m_count; k++) {
			const CodeToken &t = m_tokens.at(k);
			if (t.type == CodeToken::Label) {
				if (k > start) statement(start, k);
				addLabel(text.mid(t.start, t.length - 1));
				start = k + 1;
				continue;
			}
			if (k > start && gapBefore(k).contains(QLatin1Char(':'))) {
				statement(start, k);
				start = k;
			}
			if (isToken(t, "B256THEN") || isToken(t, "B256ELSE")) {
				statement(start, k + 1);
				start = k + 1;
			}
		}
		if (start < m_count) statement(start, m_count);
		m_comment.clear();
	}

	QVector<ProgramSymbol> finish() {
		// a variable a function names in GLOBAL is the program's, not its own
		QVector<ProgramSymbol> out;
		for (const ProgramSymbol &s : m_symbols) {
			if (s.kind == ProgramSymbol::Variable && !s.scope.isEmpty()
					&& m_globals.contains(s.name.toLower())) continue;
			out.append(s);
		}
		for (ProgramSymbol &s : out) {
			if (s.kind == ProgramSymbol::Variable && s.scope.isEmpty() && m_globals.contains(s.name.toLower()))
				s.global = true;
		}
		return out;
	}

	QStringList includes;

private:
	// a line of TYPE ... END TYPE: the name on the TYPE line, field names
	// on the others
	void typeLine() {
		for (int k = 0; k < m_tokens.size(); k++) {
			const CodeToken &t = m_tokens.at(k);
			if (t.type == CodeToken::Comment) break;
			if (isToken(t, "B256TYPEDEF")) {
				if (k + 1 >= m_tokens.size() || m_tokens.at(k + 1).type != CodeToken::Identifier) return;
				ProgramSymbol s;
				s.kind = ProgramSymbol::RecordType;
				s.name = word(k + 1);
				s.file = m_file;
				s.line = m_line;
				s.summary = summaryFrom(m_comment, s.name);
				m_types.insert(s.name.toLower());
				m_openType = m_symbols.size();
				m_symbols.append(s);
				k++;
			} else if (isToken(t, "B256ENDTYPE")) {
				if (m_openType >= 0) m_symbols[m_openType].endLine = m_line;
				m_openType = -1;
				return;
			} else if (t.type == CodeToken::Identifier && m_openType >= 0) {
				m_symbols[m_openType].fields << word(k);
			}
		}
	}

	// a word written after a dot is a field, never a variable
	bool isField(int k) const {
		const int s = m_tokens.at(k).start;
		return s > 0 && m_masked.at(s - 1) == QLatin1Char('.');
	}

	int end(int k) const { return m_tokens.at(k).start + m_tokens.at(k).length; }

	QString gapBefore(int k) const {
		int from = k ? end(k - 1) : 0;
		return m_masked.mid(from, m_tokens.at(k).start - from);
	}

	// first character after token k that is not a blank, up to the next token
	// (a ':' there means the statement ended)
	QChar nextChar(int k) const {
		int to = (k + 1 < m_count) ? m_tokens.at(k + 1).start : m_masked.size();
		for (int i = end(k); i < to; i++) {
			if (!m_masked.at(i).isSpace()) return m_masked.at(i);
		}
		return QChar();
	}

	bool isIdent(int k, int last) const {
		// a module function's name (tk_button, ma_sum) is coloured as one, but
		// to the lexer it is a name like any other
		return k < last && (m_tokens.at(k).type == CodeToken::Identifier || m_tokens.at(k).type == CodeToken::Module)
			&& !isField(k);
	}

	QString word(int k) const { return m_text.mid(m_tokens.at(k).start, m_tokens.at(k).length); }

	// token ranges of the comma-separated parts of [first, last), commas
	// inside brackets not counting
	QVector<QPair<int, int>> parts(int first, int last) const {
		QVector<QPair<int, int>> out;
		int depth = 0, from = first;
		for (int k = first + 1; k < last; k++) {
			for (QChar c : gapBefore(k)) {
				if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{')) depth++;
				else if (c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')) depth--;
				else if (c == QLatin1Char(',') && depth == 0) {
					out.append({from, k});
					from = k;
				}
			}
		}
		if (from < last) out.append({from, last});
		return out;
	}

	void statement(int first, int last) {
		QSet<int> done;			// identifiers that are not variable uses
		const CodeToken &head = m_tokens.at(first);
		const QString kw = (head.entry && head.type == CodeToken::Keyword) ? head.entry->token : QString();

		if (kw == QLatin1String("B256FUNCTION") || kw == QLatin1String("B256SUBROUTINE")) {
			if (!isIdent(first + 1, last)) return;
			ProgramSymbol s;
			s.kind = kw == QLatin1String("B256FUNCTION") ? ProgramSymbol::Function : ProgramSymbol::Subroutine;
			s.name = word(first + 1);
			s.file = m_file;
			s.line = m_line;
			s.summary = summaryFrom(m_comment, s.name);
			m_scope = s.name;
			for (int k = first + 2; k < last; k++) {
				if (!isIdent(k, last)) continue;
				bool ref = k > 0 && isToken(m_tokens.at(k - 1), "B256REF");
				s.params << (ref ? QStringLiteral("ref(%1)").arg(word(k)) : word(k));
				addVariable(word(k), true, false);
			}
			m_open = m_symbols.size();
			m_symbols.append(s);
			return;
		}
		if (kw == QLatin1String("B256ENDFUNCTION") || kw == QLatin1String("B256ENDSUBROUTINE")) {
			if (m_open >= 0) m_symbols[m_open].endLine = m_line;
			m_open = -1;
			m_scope.clear();
			return;
		}
		if (kw == QLatin1String("B256INCLUDE")) {
			if (first + 1 < last && m_tokens.at(first + 1).type == CodeToken::String) {
				const CodeToken &t = m_tokens.at(first + 1);
				includes << m_text.mid(t.start + 1, t.length - 2);
			}
			return;
		}

		if (kw == QLatin1String("B256GOTO") || kw == QLatin1String("B256GOSUB")
				|| kw == QLatin1String("B256CALL") || kw == QLatin1String("B256ONERROR")) {
			done.insert(first + 1);			// a label or subroutine, not a variable
		} else if (kw == QLatin1String("B256GLOBAL")) {
			for (int k = first + 1; k < last; k++) {
				if (!isIdent(k, last)) continue;
				m_globals.insert(word(k).toLower());
				QString saved = m_scope;
				m_scope.clear();
				addVariable(word(k), false, false);
				m_scope = saved;
				done.insert(k);
			}
		} else if (kw == QLatin1String("B256FOR") || kw == QLatin1String("B256DIM")
				|| kw == QLatin1String("B256REDIM")) {
			if (isIdent(first + 1, last)) {
				const int v = addVariable(word(first + 1), true, kw != QLatin1String("B256FOR"));
				done.insert(first + 1);
				// DIM p AS Particle, DIM swarm[100] AS Particle
				for (int k = first + 2; k + 1 < last; k++) {
					if (!isToken(m_tokens.at(k), "B256AS")) continue;
					if (isIdent(k + 1, last)) {
						m_symbols[v].recordType = word(k + 1);
						done.insert(k + 1);
					}
					break;
				}
			}
		} else if (kw == QLatin1String("B256FOREACH")) {
			for (int k = first + 1; k < last && !isToken(m_tokens.at(k), "B256IN"); k++) {
				if (!isIdent(k, last)) continue;
				addVariable(word(k), true, false);
				done.insert(k);
			}
		} else if (kw == QLatin1String("B256MAP")) {
			for (int k = first + 1; k < last; k++) {
				if (!isIdent(k, last)) continue;
				addVariable(word(k), true, false);
				done.insert(k);
			}
		} else if (kw == QLatin1String("B256INPUT") || kw == QLatin1String("B256INPUTINT")
				|| kw == QLatin1String("B256INPUTFLOAT") || kw == QLatin1String("B256INPUTSTRING")) {
			// input "prompt", v  or  input v - the variable is in the last part
			QVector<QPair<int, int>> p = parts(first + 1, last);
			if (!p.isEmpty()) {
				for (int k = p.last().first; k < p.last().second; k++) {
					if (!isIdent(k, last)) continue;
					addVariable(word(k), true, nextChar(k) == QLatin1Char('['));
					done.insert(k);
					break;
				}
			}
		}

		// assignment: [LET] name [index] = ... (or += -= *= /= &= ;= ++ --), or ++name
		int target = isToken(head, "B256LET") ? first + 1 : first;
		bool prefixStep = isToken(head, "B256ADD1") || isToken(head, "B256SUB1");	// ++a, --a
		if (prefixStep) target = first + 1;
		if (isIdent(target, last) && !done.contains(target)) {
			static const QRegularExpression assign(QStringLiteral(
				"^\\s*(\\[[^\\]]*\\]\\s*)*(=|\\+=|-=|\\*=|/=|&=|;=|\\+\\+|--)"));
			bool isAssign = prefixStep || assign.match(m_masked.mid(end(target))).hasMatch();
			if (isAssign) {
				const int v = addVariable(word(target), true, nextChar(target) == QLatin1Char('['));
				done.insert(target);
				// p = Particle(), the constructor of a type the program declares
				static const QRegularExpression ctor(QStringLiteral("^\\s*=\\s*([A-Za-z][A-Za-z0-9_$]*)\\s*\\(\\s*\\)"));
				QRegularExpressionMatch m = ctor.match(m_masked.mid(end(target)));
				if (m.hasMatch() && m_types.contains(m.captured(1).toLower())) m_symbols[v].recordType = m.captured(1);
			}
		}

		// every other name is a variable being used, unless a call follows it
		for (int k = first; k < last; k++) {
			if (!isIdent(k, last) || done.contains(k)) continue;
			QChar c = nextChar(k);
			if (c == QLatin1Char('(')) continue;		// a function call
			addVariable(word(k), false, c == QLatin1Char('['));
		}
	}

	void addLabel(const QString &name) {
		ProgramSymbol s;
		s.kind = ProgramSymbol::Label;
		s.name = name.trimmed();
		s.file = m_file;
		s.line = m_line;
		m_symbols.append(s);
	}

	// index of the variable's symbol
	int addVariable(const QString &name, bool assigned, bool array) {
		const QString key = m_scope.toLower() + QLatin1Char('\n') + name.toLower();
		auto it = m_variables.find(key);
		if (it != m_variables.end()) {
			ProgramSymbol &s = m_symbols[it.value()];
			s.assigned |= assigned;
			s.array |= array;
			return it.value();
		}
		ProgramSymbol s;
		s.kind = ProgramSymbol::Variable;
		s.name = name;
		s.file = m_file;
		s.line = m_line;
		s.scope = m_scope;
		s.assigned = assigned;
		s.array = array;
		m_variables.insert(key, m_symbols.size());
		m_symbols.append(s);
		return m_symbols.size() - 1;
	}

	QString m_file;
	int m_line = 0;
	QString m_text, m_masked;
	QVector<CodeToken> m_tokens;
	int m_count = 0;					// tokens before any comment
	QStringList m_comment;				// comment lines just above
	QString m_scope;					// function or subroutine being read
	int m_open = -1;					// its index in m_symbols
	bool m_typeBody = false;			// the line starts inside TYPE ... END TYPE
	int m_openType = -1;				// that record type's index in m_symbols
	QSet<QString> m_types;				// lower-case names of the record types so far
	QVector<ProgramSymbol> m_symbols;
	QHash<QString, int> m_variables;	// scope \n lower-case name -> index
	QSet<QString> m_globals;
};

}

QVector<ProgramSymbol> ProgramSymbols::scanText(const QString &text, const QString &file, QStringList *includeNames) {
	Scanner scanner(file);
	const QStringList lines = text.split(QLatin1Char('\n'));
	for (int i = 0; i < lines.size(); i++) {
		QString l = lines.at(i);
		if (l.endsWith(QLatin1Char('\r'))) l.chop(1);
		scanner.line(l, i + 1);
	}
	if (includeNames) *includeNames = scanner.includes;
	return scanner.finish();
}

QString ProgramSymbols::resolveInclude(const QString &name, const QString &programFolder) {
	QStringList candidates;
	if (QFileInfo(name).isAbsolute()) {
		candidates << name;
	} else {
		if (!programFolder.isEmpty()) candidates << QDir(programFolder).filePath(name);
		// from a project root, its modules folder comes next, as in a run
		// (IncludeResolver's project search)
		const BasicProject *project = BasicProject::active();
		if (project && BasicProject::samePath(programFolder, project->root()))
			candidates << QDir(project->folder(QStringLiteral("modules"))).filePath(name);
		const QString exe = QCoreApplication::applicationDirPath();
		candidates << QDir(exe).filePath(name) << QDir(exe).filePath(QStringLiteral("Modules/") + name);
#ifdef __EMSCRIPTEN__
		candidates << QStringLiteral("/Modules/") + name;
#endif
	}
	for (const QString &c : candidates) {
		QFileInfo fi(c);
		if (fi.isFile()) return fi.absoluteFilePath();
	}
	return QString();
}

ProgramSymbols::ProgramSymbols(QTextDocument *doc, QObject *parent)
	: QObject(parent), m_doc(doc) {
	m_timer.setSingleShot(true);
	m_timer.setInterval(RESCAN_DELAY_MS);
	connect(&m_timer, &QTimer::timeout, this, &ProgramSymbols::rescan);
	connect(doc, &QTextDocument::contentsChanged, &m_timer, [this]() { m_timer.start(); });
	m_timer.start();
}

void ProgramSymbols::refresh() {
	m_timer.stop();
	rescan();
}

const ProgramSymbols::Cached *ProgramSymbols::scanFile(const QString &path) {
	QFileInfo fi(path);
	auto it = m_cache.find(path);
	if (it != m_cache.end() && it->modified == fi.lastModified()) return &it.value();
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return nullptr;
	Cached c;
	c.modified = fi.lastModified();
	c.symbols = scanText(QString::fromUtf8(f.readAll()), path, &c.includes);
	return &(m_cache[path] = c);
}

void ProgramSymbols::rescan() {
	QStringList names;
	m_symbols = scanText(m_doc->toPlainText(), QString(), &names);
	m_included.clear();
	const QString folder = m_folderOf ? m_folderOf() : QString();

	// an included file's own INCLUDEs are found from the program's folder too,
	// as the lexer opens them relative to where the program runs
	QStringList todo = names;
	while (!todo.isEmpty()) {
		const QString path = resolveInclude(todo.takeFirst(), folder);
		if (path.isEmpty() || m_included.contains(path)) continue;
		m_included << path;
		const Cached *c = scanFile(path);
		if (!c) continue;
		m_symbols += c->symbols;
		todo = c->includes + todo;
	}
	emit updated();
}

QString ProgramSymbols::scopeAt(int line) const {
	QString scope;
	int best = 0;
	for (const ProgramSymbol &s : m_symbols) {
		if (!s.file.isEmpty() || (s.kind != ProgramSymbol::Function && s.kind != ProgramSymbol::Subroutine))
			continue;
		if (line >= s.line && (s.endLine == 0 || line <= s.endLine) && s.line > best) {
			best = s.line;
			scope = s.name;
		}
	}
	return scope;
}

QVector<ProgramSymbol> ProgramSymbols::visibleAt(int line) const {
	const QString scope = scopeAt(line);
	QVector<ProgramSymbol> out;
	for (const ProgramSymbol &s : m_symbols) {
		if (s.kind != ProgramSymbol::Variable) {
			out.append(s);
		} else if (scope.isEmpty()) {
			if (s.scope.isEmpty()) out.append(s);
		} else if (s.global || (s.file.isEmpty() && s.scope.compare(scope, Qt::CaseInsensitive) == 0)) {
			out.append(s);
		}
	}
	return out;
}
