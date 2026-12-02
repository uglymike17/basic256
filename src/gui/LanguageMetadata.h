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

#ifndef __LANGUAGEMETADATA_H
#define __LANGUAGEMETADATA_H

#include <QHash>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

// One keyword, constant, operator or module function, as described by
// resources/language/basic256.json - the single description of the language
// that the highlighter, F1 help and (later) completion, hints and diagnostics
// share. The file is maintained by hand and checked against the lexer,
// grammar and modules in CI (utility_maintenance_programs/
// check_language_metadata.py).
struct LanguageEntry {
	QString name;			// preferred spelling, e.g. "begin case"
	QString token;			// the lexer's token, e.g. "B256BEGINCASE"; empty for module functions
	QString kind;			// statement function constant operator keyword (subroutine for modules)
	QString category;
	QString module;			// "toolkit.kbs" etc., empty for the language itself
	QString doc;			// docs page, e.g. "case" or "modules#the-math-module"; may be empty
	QString summary;
	QStringList spellings;
	bool hidden = false;
	bool noArgsColonRule = false;	// "cls:" is the statement, not a label
	QJsonObject raw;		// the whole entry, for forms, parameters, examples...

	bool isModule() const { return !module.isEmpty(); }
	bool isConstant() const { return kind == QLatin1String("constant"); }
};

class LanguageMetadata {
public:
	// Loaded from the resource on first use. If the file is missing or broken
	// every lookup simply finds nothing.
	static const LanguageMetadata &instance();

	// Use the summaries of resources/language/basic256_<lang>.json ("de",
	// "pt_PT" -> "pt"); entries it does not cover, and English, keep the
	// English ones. Pointers into entries() stay valid.
	static void setLanguage(const QString &localeCode);

	bool isLoaded() const { return m_loaded; }
	const QVector<LanguageEntry> &entries() const { return m_entries; }

	// Entry spelled exactly like this one-word, lower-case identifier, or null.
	const LanguageEntry *lookupWord(const QString &lowerWord) const;

	// Keywords written as two words ("end if", "input integer") whose first
	// word is lowerWord, each with a regex to try at that point in the line.
	struct MultiWord {
		QRegularExpression pattern;	// case-insensitive, anchored by the caller
		const LanguageEntry *entry;
	};
	const QVector<MultiWord> multiWords(const QString &lowerWord) const { return m_multi.value(lowerWord); }

	// Code templates offered by completion ("for" -> for ... next). The body
	// marks places to fill in as ${1:default} and where the cursor ends as $0.
	struct Snippet {
		QString trigger;
		QString label;
		QString body;
	};
	const QVector<Snippet> &snippets() const { return m_snippets; }

private:
	LanguageMetadata();
	void load();
	static LanguageMetadata &mutableInstance();
	void applyLanguage(const QString &lang);
	void addEntry(const QJsonObject &o, bool module);

	bool m_loaded = false;
	QVector<LanguageEntry> m_entries;
	QHash<QString, int> m_byWord;					// spelling -> index in m_entries
	QHash<QString, QVector<MultiWord>> m_multi;		// first word -> candidates
	QVector<Snippet> m_snippets;
	QStringList m_englishSummaries;		// per entry, to go back to English
};

#endif	// __LANGUAGEMETADATA_H
