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

// Tests for ProjectFileOps, the Project window's file operations. Built only
// with -DBASIC256_BUILD_TESTS=ON; CI runs it on Linux x86_64:
//
//   cmake -B build -DBASIC256_BUILD_TESTS=ON && cmake --build build --target ProjectFileOpsTest
//   QT_QPA_PLATFORM=offscreen build/ProjectFileOpsTest
//
// Every test works in its own QTemporaryDir holding a small project.

#include <memory>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include "BasicProject.h"
#include "ProjectFileOps.h"

using namespace ProjectFileOps;

class ProjectFileOpsTest : public QObject {
	Q_OBJECT

private:
	std::unique_ptr<QTemporaryDir> m_dir;
	std::unique_ptr<BasicProject> m_project;
	QString m_root;

	void write(const QString &rel, const QByteArray &content = QByteArray("x")) {
		const QString path = m_root + QLatin1Char('/') + rel;
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(content);
	}
	QString abs(const QString &rel) const { return m_root + QLatin1Char('/') + rel; }
	QByteArray read(const QString &rel) const {
		QFile f(abs(rel));
		return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
	}
	// the name as the folder holds it (the case matters on Windows)
	bool listed(const QString &dir, const QString &name) const {
		return QDir(abs(dir)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).contains(name);
	}
	static ConflictPolicy always(Choice c) {
		return [c](const QString &) { return c; };
	}

private slots:
	void init() {
		m_dir.reset(new QTemporaryDir());
		QVERIFY(m_dir->isValid());
		const QString folder = m_dir->path() + QStringLiteral("/Game");
		QVERIFY(QDir().mkpath(folder));
		QFile m(folder + QStringLiteral("/project.json"));
		QVERIFY(m.open(QIODevice::WriteOnly));
		m.write("{ \"format\": \"basic256-project\", \"formatVersion\": 1, \"main\": \"main.kbs\" }\n");
		m.close();
		QFile k(folder + QStringLiteral("/main.kbs"));
		QVERIFY(k.open(QIODevice::WriteOnly));
		k.write("print 1\n");
		k.close();
		QString error;
		m_project = BasicProject::load(folder, &error);
		QVERIFY2(m_project, qPrintable(error));
		m_root = m_project->root();
	}

	void cleanup() {
		m_project.reset();
		m_dir.reset();
	}

	void validateName_data() {
		QTest::addColumn<QString>("name");
		QTest::addColumn<bool>("ok");
		QTest::newRow("plain") << "physics.kbs" << true;
		QTest::newRow("numbered copy") << "sound (2).wav" << true;
		QTest::newRow("no extension") << "Levels" << true;
		QTest::newRow("hindi") << QString::fromUtf8("\xE0\xA4\x96\xE0\xA5\x87\xE0\xA4\xB2.kbs") << true;
		QTest::newRow("empty") << "" << false;
		QTest::newRow("slash") << "a/b.kbs" << false;
		QTest::newRow("backslash") << "a\\b.kbs" << false;
		QTest::newRow("colon") << "c:x" << false;
		QTest::newRow("star") << "a*.kbs" << false;
		QTest::newRow("question") << "a?.kbs" << false;
		QTest::newRow("quote") << "a\".kbs" << false;
		QTest::newRow("angle") << "a<b>" << false;
		QTest::newRow("pipe") << "a|b" << false;
		QTest::newRow("control") << QStringLiteral("a\tb") << false;
		QTest::newRow("leading space") << " a.kbs" << false;
		QTest::newRow("trailing space") << "a.kbs " << false;
		QTest::newRow("trailing dot") << "readme." << false;
		QTest::newRow("leading dot") << ".hidden" << false;
		QTest::newRow("dotdot") << ".." << false;
		QTest::newRow("reserved") << "CON" << false;
		QTest::newRow("reserved lower") << "nul" << false;
		QTest::newRow("reserved with extension") << "com1.kbs" << false;
		QTest::newRow("reserved two extensions") << "Lpt9.tar.gz" << false;
		QTest::newRow("not reserved") << "console.kbs" << true;
		QTest::newRow("128 chars") << QString(124, QLatin1Char('a')) + ".kbs" << true;
		QTest::newRow("129 chars") << QString(125, QLatin1Char('a')) + ".kbs" << false;
	}
	void validateName() {
		QFETCH(QString, name);
		QFETCH(bool, ok);
		QCOMPARE(ProjectFileOps::validateName(name).isEmpty(), ok);
	}

	void uniqueName() {
		QCOMPARE(ProjectFileOps::uniqueName(m_root, "sound.wav"), QString("sound.wav"));
		write("sound.wav");
		QCOMPARE(ProjectFileOps::uniqueName(m_root, "sound.wav"), QString("sound (2).wav"));
		write("sound (2).wav");
		QCOMPARE(ProjectFileOps::uniqueName(m_root, "sound.wav"), QString("sound (3).wav"));
		QVERIFY(QDir().mkpath(abs("Assets")));
		QCOMPARE(ProjectFileOps::uniqueName(m_root, "Assets"), QString("Assets (2)"));
		write("README");
		QCOMPARE(ProjectFileOps::uniqueName(m_root, "README"), QString("README (2)"));
		if (BasicProject::caseInsensitiveFs()) {
			// the same file there
			QCOMPARE(ProjectFileOps::uniqueName(m_root, "SOUND.wav"), QString("SOUND (3).wav"));
			QVERIFY(existsLike(m_root, "Sound.WAV"));
		} else {
			QCOMPARE(ProjectFileOps::uniqueName(m_root, "SOUND.wav"), QString("SOUND.wav"));
			QVERIFY(!existsLike(m_root, "Sound.WAV"));
		}
	}

	void kindOf() {
		QVERIFY(QDir().mkpath(abs("Assets")));
		QCOMPARE(ProjectFileOps::kindOf(abs("Assets")), Kind::Folder);
		QCOMPARE(ProjectFileOps::kindOf(abs("main.kbs")), Kind::Program);
		QCOMPARE(ProjectFileOps::kindOf(abs("Modules/Physics.KBS")), Kind::Program);
		QCOMPARE(ProjectFileOps::kindOf(abs("ball.png")), Kind::Image);
		QCOMPARE(ProjectFileOps::kindOf(abs("photo.JPEG")), Kind::Image);
		QCOMPARE(ProjectFileOps::kindOf(abs("logo.svg")), Kind::Image);
		QCOMPARE(ProjectFileOps::kindOf(abs("bounce.wav")), Kind::Sound);
		QCOMPARE(ProjectFileOps::kindOf(abs("song.ogg")), Kind::Sound);
		QCOMPARE(ProjectFileOps::kindOf(abs("README.md")), Kind::Text);
		QCOMPARE(ProjectFileOps::kindOf(abs("project.json")), Kind::Text);
		QCOMPARE(ProjectFileOps::kindOf(abs("scores.csv")), Kind::Text);
		QCOMPARE(ProjectFileOps::kindOf(abs("game.zip")), Kind::Other);
		QCOMPARE(ProjectFileOps::kindOf(abs("Makefile")), Kind::Other);
	}

	void createFileAndFolder() {
		Result r = createFile(*m_project, abs("Modules/physics.kbs"), "# physics\n");
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(read("Modules/physics.kbs"), QByteArray("# physics\n"));
		// never over a file that is there
		r = createFile(*m_project, abs("Modules/physics.kbs"), "other");
		QVERIFY(!r.ok);
		QCOMPARE(read("Modules/physics.kbs"), QByteArray("# physics\n"));
		r = createFolder(*m_project, abs("Levels"));
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(QFileInfo(abs("Levels")).isDir());
		QVERIFY(!createFolder(*m_project, abs("Levels")).ok);
	}

	void rename() {
		write("Modules/physics.kbs");
		Result r = ProjectFileOps::rename(*m_project, abs("Modules/physics.kbs"), "motion.kbs");
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(listed("Modules", "motion.kbs"));
		QVERIFY(!listed("Modules", "physics.kbs"));
		QCOMPARE(r.moved.size(), 1);
		QCOMPARE(r.moved.value(abs("Modules/physics.kbs")), abs("Modules/motion.kbs"));
		// to a name that is taken
		write("Modules/other.kbs");
		QVERIFY(!ProjectFileOps::rename(*m_project, abs("Modules/motion.kbs"), "other.kbs").ok);
		QVERIFY(!ProjectFileOps::rename(*m_project, abs("Modules/motion.kbs"), "bad/name.kbs").ok);
	}

	void renameCaseOnly() {
		write("Modules/physics.kbs", "keep me");
		Result r = ProjectFileOps::rename(*m_project, abs("Modules/physics.kbs"), "Physics.kbs");
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(listed("Modules", "Physics.kbs"));
		QVERIFY(!listed("Modules", "physics.kbs"));
		QCOMPARE(read("Modules/Physics.kbs"), QByteArray("keep me"));
		// no temporary name left behind
		QCOMPARE(QDir(abs("Modules")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size(), 1);
	}

	void renameFolderMapsEveryFile() {
		write("Levels/one.txt");
		write("Levels/deep/two.txt");
		Result r = ProjectFileOps::rename(*m_project, abs("Levels"), "Maps");
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(r.moved.size(), 2);
		QCOMPARE(r.moved.value(abs("Levels/one.txt")), abs("Maps/one.txt"));
		QCOMPARE(r.moved.value(abs("Levels/deep/two.txt")), abs("Maps/deep/two.txt"));
	}

	void moveFolderMapsEveryFile() {
		write("Modules/sub/a.kbs", "a");
		write("Modules/sub/b.txt", "b");
		write("Modules/sub/inner/c.png", "c");
		QVERIFY(QDir().mkpath(abs("Assets")));
		Result r = move(*m_project, { abs("Modules/sub") }, abs("Assets"), always(Choice::Cancel));
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(r.moved.size(), 3);
		QCOMPARE(r.moved.value(abs("Modules/sub/a.kbs")), abs("Assets/sub/a.kbs"));
		QCOMPARE(r.moved.value(abs("Modules/sub/b.txt")), abs("Assets/sub/b.txt"));
		QCOMPARE(r.moved.value(abs("Modules/sub/inner/c.png")), abs("Assets/sub/inner/c.png"));
		QCOMPARE(read("Assets/sub/inner/c.png"), QByteArray("c"));
		QVERIFY(!QFileInfo::exists(abs("Modules/sub")));
	}

	void moveFolderIntoItselfIsRefused() {
		write("Levels/deep/one.txt");
		QVERIFY(!move(*m_project, { abs("Levels") }, abs("Levels"), always(Choice::Replace)).ok);
		QVERIFY(!move(*m_project, { abs("Levels") }, abs("Levels/deep"), always(Choice::Replace)).ok);
		QVERIFY(QFileInfo::exists(abs("Levels/deep/one.txt")));
	}

	void projectJsonAndRootAreProtected() {
		QVERIFY(QDir().mkpath(abs("Assets")));
		QVERIFY(!ProjectFileOps::rename(*m_project, m_project->manifestPath(), "settings.json").ok);
		QVERIFY(!move(*m_project, { m_project->manifestPath() }, abs("Assets"), always(Choice::Replace)).ok);
		QVERIFY(!moveToTrash(*m_project, { m_project->manifestPath() }).ok);
		QVERIFY(!removePermanently(*m_project, { m_project->manifestPath() }).ok);
		QVERIFY(!removePermanently(*m_project, { m_root }).ok);
		QVERIFY(QFileInfo::exists(m_project->manifestPath()));
	}

	void targetOutsideRootIsRefused() {
		const QString outside = m_dir->path() + QStringLiteral("/Elsewhere");
		QVERIFY(QDir().mkpath(outside));
		write("ball.png");
		QVERIFY(!createFile(*m_project, m_root + QStringLiteral("/../outside.txt"), "x").ok);
		QVERIFY(!QFileInfo::exists(m_dir->path() + QStringLiteral("/outside.txt")));
		QVERIFY(!createFolder(*m_project, outside + QStringLiteral("/New")).ok);
		QVERIFY(!copyInto(*m_project, { abs("ball.png") }, outside, always(Choice::Replace)).ok);
		QVERIFY(!move(*m_project, { abs("ball.png") }, outside, always(Choice::Replace)).ok);
		QVERIFY(QFileInfo::exists(abs("ball.png")));
		QVERIFY(QDir(outside).isEmpty());
		// and nothing outside may be deleted or renamed
		QFile f(outside + QStringLiteral("/theirs.txt"));
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.close();
		QVERIFY(!removePermanently(*m_project, { f.fileName() }).ok);
		QVERIFY(!ProjectFileOps::rename(*m_project, f.fileName(), "mine.txt").ok);
		QVERIFY(QFileInfo::exists(f.fileName()));
	}

	void copyFromOutside() {
		const QString outside = m_dir->path() + QStringLiteral("/Desktop");
		QVERIFY(QDir().mkpath(outside + QStringLiteral("/pics")));
		QFile a(outside + QStringLiteral("/ball.png"));
		QVERIFY(a.open(QIODevice::WriteOnly));
		a.write("new");
		a.close();
		QFile b(outside + QStringLiteral("/pics/sky.png"));
		QVERIFY(b.open(QIODevice::WriteOnly));
		b.close();
		Result r = copyInto(*m_project, { a.fileName(), outside + QStringLiteral("/pics") }, abs("Assets"), always(Choice::Cancel));
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(read("Assets/ball.png"), QByteArray("new"));
		QVERIFY(QFileInfo::exists(abs("Assets/pics/sky.png")));
		// copied, never moved
		QVERIFY(QFileInfo::exists(a.fileName()));
		QVERIFY(QFileInfo::exists(b.fileName()));
	}

	void conflicts_data() {
		QTest::addColumn<int>("choice");
		QTest::newRow("replace") << int(Choice::Replace);
		QTest::newRow("keep both") << int(Choice::KeepBoth);
		QTest::newRow("skip") << int(Choice::Skip);
		QTest::newRow("cancel") << int(Choice::Cancel);
	}
	void conflicts() {
		QFETCH(int, choice);
		const Choice c = Choice(choice);
		const QString outside = m_dir->path() + QStringLiteral("/Desktop");
		QVERIFY(QDir().mkpath(outside));
		for (const char *name : { "ball.png", "sky.png" }) {
			QFile f(outside + QLatin1Char('/') + QLatin1String(name));
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.write("new");
		}
		write("Assets/ball.png", "old");
		QStringList asked;
		const ConflictPolicy policy = [&asked, c](const QString &existing) { asked << existing; return c; };
		Result r = copyInto(*m_project, { outside + QStringLiteral("/ball.png"), outside + QStringLiteral("/sky.png") },
		                    abs("Assets"), policy);
		QCOMPARE(asked, QStringList() << abs("Assets/ball.png"));
		QVERIFY(r.ok);
		switch (c) {
			case Choice::Replace:
				QCOMPARE(read("Assets/ball.png"), QByteArray("new"));
				QVERIFY(QFileInfo::exists(abs("Assets/sky.png")));
				break;
			case Choice::KeepBoth:
				QCOMPARE(read("Assets/ball.png"), QByteArray("old"));
				QCOMPARE(read("Assets/ball (2).png"), QByteArray("new"));
				QVERIFY(QFileInfo::exists(abs("Assets/sky.png")));
				break;
			case Choice::Skip:
				QCOMPARE(read("Assets/ball.png"), QByteArray("old"));
				QVERIFY(!QFileInfo::exists(abs("Assets/ball (2).png")));
				QVERIFY(QFileInfo::exists(abs("Assets/sky.png")));
				break;
			case Choice::Cancel:
				QVERIFY(r.cancelled);
				QCOMPARE(read("Assets/ball.png"), QByteArray("old"));
				// stopped there: what came after was not copied
				QVERIFY(!QFileInfo::exists(abs("Assets/sky.png")));
				break;
		}
	}

	void moveWithConflict() {
		write("ball.png", "moving");
		write("Assets/ball.png", "there");
		Result r = move(*m_project, { abs("ball.png") }, abs("Assets"), always(Choice::KeepBoth));
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(r.moved.value(abs("ball.png")), abs("Assets/ball (2).png"));
		QCOMPARE(read("Assets/ball (2).png"), QByteArray("moving"));
		QCOMPARE(read("Assets/ball.png"), QByteArray("there"));
		QVERIFY(!QFileInfo::exists(abs("ball.png")));
	}

	void removePermanentlyRemovesFolders() {
		write("Levels/deep/one.txt");
		Result r = removePermanently(*m_project, { abs("Levels") });
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(r.removed, QStringList() << abs("Levels"));
		QVERIFY(!QFileInfo::exists(abs("Levels")));
	}
};

QTEST_GUILESS_MAIN(ProjectFileOpsTest)
#include "ProjectFileOpsTest.moc"
