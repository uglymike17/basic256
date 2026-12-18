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

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QtDebug>

#include "LanguageMetadata.h"

LanguageMetadata &LanguageMetadata::mutableInstance() {
	static LanguageMetadata metadata;
	return metadata;
}

const LanguageMetadata &LanguageMetadata::instance() {
	return mutableInstance();
}

void LanguageMetadata::setLanguage(const QString &localeCode) {
	mutableInstance().applyLanguage(localeCode.left(2).toLower());
}

void LanguageMetadata::applyLanguage(const QString &lang) {
	if (m_englishSummaries.size() != m_entries.size()) {
		m_englishSummaries.clear();
		for (const LanguageEntry &e : m_entries) m_englishSummaries << e.summary;
	}
	for (int i = 0; i < m_entries.size(); i++) m_entries[i].summary = m_englishSummaries.at(i);
	if (lang.isEmpty() || lang == QLatin1String("en")) return;

	QFile f(QStringLiteral(":/language/basic256_%1.json").arg(lang));
	if (!f.open(QIODevice::ReadOnly)) return;		// no docs in that language
	const QJsonObject translated = QJsonDocument::fromJson(f.readAll()).object()
		.value(QStringLiteral("keywords")).toObject();
	for (int i = 0; i < m_entries.size(); i++) {
		if (m_entries.at(i).isModule()) continue;
		const QString s = translated.value(m_entries.at(i).name).toObject()
			.value(QStringLiteral("summary")).toString();
		if (!s.isEmpty()) m_entries[i].summary = s;
	}
}

LanguageMetadata::LanguageMetadata() {
	load();
}

void LanguageMetadata::load() {
	QFile f(QStringLiteral(":/language/basic256.json"));
	if (!f.open(QIODevice::ReadOnly)) {
		qWarning() << "language metadata: cannot open" << f.fileName();
		return;
	}
	QJsonParseError err;
	QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) {
		qWarning() << "language metadata:" << err.errorString() << "at" << err.offset;
		return;
	}
	const QJsonObject root = doc.object();
	const QJsonArray keywords = root.value(QStringLiteral("keywords")).toArray();
	const QJsonArray modules = root.value(QStringLiteral("moduleEntries")).toArray();
	m_entries.reserve(keywords.size() + modules.size());
	for (const QJsonValue &v : keywords) addEntry(v.toObject(), false);
	for (const QJsonValue &v : modules) addEntry(v.toObject(), true);
	for (const QJsonValue &v : root.value(QStringLiteral("snippets")).toArray()) {
		const QJsonObject o = v.toObject();
		m_snippets.append({o.value(QStringLiteral("trigger")).toString(),
			o.value(QStringLiteral("label")).toString(), o.value(QStringLiteral("body")).toString()});
	}

	// Index only once every entry is in place: m_entries must not grow after
	// pointers into it have been handed out to m_multi.
	for (int i = 0; i < m_entries.size(); i++) {
		const LanguageEntry &e = m_entries.at(i);
		bool multi = false;
		for (const QString &s : e.spellings) {
			if (s.contains(QLatin1Char(' '))) {
				multi = true;
			} else if (!m_byWord.contains(s)) {
				m_byWord.insert(s, i);
			}
		}
		if (multi) {
			// the spellings say where it may be split; the match regex from the
			// lexer says how ("end[ \t]*if" - any run of blanks, or none)
			QString rx = e.raw.value(QStringLiteral("match")).toString();
			QRegularExpression re(QStringLiteral("(?:") + rx + QStringLiteral(")"),
				QRegularExpression::CaseInsensitiveOption);
			if (rx.isEmpty() || !re.isValid()) {
				qWarning() << "language metadata: bad match regex for" << e.name;
				continue;
			}
			QStringList firsts;
			for (const QString &s : e.spellings) {
				QString first = s.section(QLatin1Char(' '), 0, 0);
				if (s.contains(QLatin1Char(' ')) && !firsts.contains(first)) firsts << first;
			}
			for (const QString &first : firsts) m_multi[first].append({re, &m_entries[i]});
		}
	}
	m_loaded = true;
}

void LanguageMetadata::addEntry(const QJsonObject &o, bool module) {
	LanguageEntry e;
	e.name = o.value(QStringLiteral("name")).toString();
	e.token = o.value(QStringLiteral("token")).toString();
	e.kind = o.value(QStringLiteral("kind")).toString();
	e.category = o.value(QStringLiteral("category")).toString();
	e.module = module ? o.value(QStringLiteral("module")).toString() : QString();
	e.doc = o.value(QStringLiteral("doc")).toString();
	e.summary = o.value(QStringLiteral("summary")).toString();
	e.hidden = o.value(QStringLiteral("hidden")).toBool();
	e.noArgsColonRule = o.value(QStringLiteral("noArgsColonRule")).toBool();
	const QJsonArray sp = o.value(QStringLiteral("spellings")).toArray();
	for (const QJsonValue &v : sp) e.spellings << v.toString().toLower();
	if (e.spellings.isEmpty()) e.spellings << e.name.toLower();
	e.raw = o;
	m_entries.append(e);
}

const LanguageEntry *LanguageMetadata::lookupWord(const QString &lowerWord) const {
	auto it = m_byWord.constFind(lowerWord);
	return it == m_byWord.constEnd() ? nullptr : &m_entries.at(it.value());
}
