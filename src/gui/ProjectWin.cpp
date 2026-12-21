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

#include <memory>

#include <QAction>
#include <QApplication>
#include <QAudioOutput>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QDropEvent>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QFileDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPalette>
#include <QPushButton>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#if QT_CONFIG(process)
#include <QProcess>
#endif

#include "AssetPreview.h"
#include "BasicProject.h"
#include "Constants.h"
#include "EditorTheme.h"
#include "ProjectFileOps.h"
#include "ProjectTreeModel.h"
#include "ProjectWin.h"

ProjectWin::ProjectWin(ProjectHost *host, QWidget *parent)
	: QWidget(parent), m_host(host) {
	m_stack = new QStackedWidget(this);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(m_stack);

	// No project open. Only seen by someone who turns the window on through
	// the View menu: opening a project shows the tree instead, and closing it
	// hides the window again.
	m_emptyPage = new QWidget();
	// named, and told to paint its style sheet background, so applyTheme()
	// can colour the page itself and not every widget on it
	m_emptyPage->setObjectName("projectEmptyPage");
	m_emptyPage->setAttribute(Qt::WA_StyledBackground);
	QVBoxLayout *emptyLayout = new QVBoxLayout(m_emptyPage);
	emptyLayout->addStretch(1);
	m_emptyLabel = new QLabel(tr("No project is open. A project keeps a program's files, modules, pictures and sounds together in one folder."));
	m_emptyLabel->setWordWrap(true);
	m_emptyLabel->setAlignment(Qt::AlignCenter);
	emptyLayout->addWidget(m_emptyLabel);
	m_newButton = new QPushButton(tr("New Project..."));
	m_openButton = new QPushButton(tr("Open Project..."));
	// read out by screen readers without the dots
	m_newButton->setAccessibleName(tr("New Project"));
	m_openButton->setAccessibleName(tr("Open Project"));
	emptyLayout->addWidget(m_newButton, 0, Qt::AlignHCenter);
	emptyLayout->addWidget(m_openButton, 0, Qt::AlignHCenter);
	emptyLayout->addStretch(1);
	m_stack->addWidget(m_emptyPage);
	connect(m_newButton, &QPushButton::clicked, this, [this]() { m_host->requestNewProject(); });
	connect(m_openButton, &QPushButton::clicked, this, [this]() { m_host->requestOpenProject(); });

	m_tree = new QTreeView();
	m_tree->setHeaderHidden(true);
	m_tree->setAccessibleName(tr("Project files"));
	m_tree->setUniformRowHeights(true);
	m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_stack->addWidget(m_tree);
	// doubleClicked rather than activated: activated also fires on a single
	// click where the desktop is set to open things that way, and a student
	// browsing the tree should not get a tab for every file they click.
	connect(m_tree, &QTreeView::doubleClicked, this, [this](const QModelIndex &index) { activate(index, false); });
	m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_tree, &QTreeView::customContextMenuRequested, this, &ProjectWin::showContextMenu);
	// The tree's keys are handled in eventFilter(), not as shortcuts: Ctrl+C
	// is also the Edit menu's Copy, and two shortcuts on one key fire neither
	// (Qt calls it ambiguous). Taking the ShortcutOverride for them while the
	// tree has the focus keeps them the tree's, and the editor's elsewhere.
	m_tree->installEventFilter(this);
	// Dragging: an item onto a folder moves it, onto the editor inserts its
	// path (ProjectTreeModel); files from other programs are copied in
	// (dropFromOutside()).
	m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_tree->setDragDropMode(QAbstractItemView::DragDrop);
	m_tree->setDefaultDropAction(Qt::MoveAction);
	m_tree->setDropIndicatorShown(true);
	// drag events may come to the viewport or to the view itself
	m_tree->viewport()->installEventFilter(this);
	// the empty state takes a project folder
	setAcceptDrops(true);

	// the keys are only shown in the menu (after the tab), not registered
	auto withKey = [](const QString &text, const QKeySequence &key) {
		return text + QLatin1Char('\t') + key.toString(QKeySequence::NativeText);
	};
	m_actOpen = new QAction(withKey(tr("Open"), QKeySequence(Qt::Key_Enter)), this);
	m_actOpenSystem = new QAction(tr("Open with System Application"), this);
#if defined(Q_OS_WIN)
	m_actShowIn = new QAction(tr("Show in Explorer"), this);
#elif defined(Q_OS_MACOS)
	m_actShowIn = new QAction(tr("Show in Finder"), this);
#else
	m_actShowIn = new QAction(tr("Show in File Manager"), this);
#endif
	m_actInsertPath = new QAction(tr("Insert Path at Cursor"), this);
	m_actCopyPath = new QAction(withKey(tr("Copy Relative Path"), QKeySequence(QKeySequence::Copy)), this);
	m_actSetMain = new QAction(tr("Set as Main File"), this);
	connect(m_actOpen, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		if (sel.size() == 1) openPath(sel.first());
	});
	connect(m_actOpenSystem, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		if (sel.size() == 1) openWithSystem(sel.first());
	});
	connect(m_actShowIn, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		showInFileManager(sel.isEmpty() ? (m_project ? m_project->root() : QString()) : sel.first());
	});
	connect(m_actInsertPath, &QAction::triggered, this, &ProjectWin::insertPaths);
	connect(m_actCopyPath, &QAction::triggered, this, &ProjectWin::copyRelativePaths);
	connect(m_actSetMain, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		if (sel.size() == 1 && m_host->canModifyFiles()) m_host->setMainFile(sel.first());
	});
	m_actNewModule = new QAction(tr("New Module..."), this);
	m_actNewFolder = new QAction(tr("New Folder..."), this);
	m_actAddFiles = new QAction(tr("Add Existing Files..."), this);
	m_actRename = new QAction(withKey(tr("Rename..."), QKeySequence(Qt::Key_F2)), this);
	m_actDelete = new QAction(withKey(tr("Delete"), QKeySequence(QKeySequence::Delete)), this);
	connect(m_actNewModule, &QAction::triggered, this, &ProjectWin::newModule);
	connect(m_actNewFolder, &QAction::triggered, this, &ProjectWin::newFolder);
	connect(m_actAddFiles, &QAction::triggered, this, &ProjectWin::addExistingFiles);
	connect(m_actRename, &QAction::triggered, this, &ProjectWin::renameSelected);
	connect(m_actDelete, &QAction::triggered, this, &ProjectWin::deleteSelected);

	setProject(nullptr);
	applyTheme();
}

ProjectWin::~ProjectWin() {
	stopSound();
}

QString ProjectWin::titleText() const {
	if (!m_project) return tr("Project");
	return tr("Project") + QStringLiteral(" ") + QChar(0x2014) + QStringLiteral(" ") + m_project->name();
}

void ProjectWin::setProject(const BasicProject *p) {
	stopSound();
	if (m_preview) m_preview->close();
	m_project = p;
	m_pendingExpand.clear();
	m_pendingTopLevel = false;
	m_pendingCurrent.clear();
	// a new model for each project: nothing of the last folder stays cached
	m_tree->setModel(nullptr);
	delete m_model;
	m_model = nullptr;
	if (!m_project) {
		m_stack->setCurrentWidget(m_emptyPage);
		emit titleChanged(titleText());
		return;
	}
	m_model = new ProjectTreeModel(m_project->root(), this);
	m_tree->setModel(m_model);
	// the name column only; QFileSystemModel's size, type and date are noise here
	for (int c = 1; c < m_model->columnCount(m_model->rootIndex()); c++) m_tree->hideColumn(c);
	m_tree->setRootIndex(m_model->rootIndex());
	m_model->setMainFile(m_project->mainFile());
	m_model->setModifiedFiles(m_modified);
	m_model->setMoveHandler([this](const QStringList &sources, const QString &targetDir) { moveIntoFolder(sources, targetDir); });
	connect(m_model->fileModel(), &QFileSystemModel::directoryLoaded, this, [this](const QString &) { applyPending(); });
	// a new selection model comes with each model
	connect(m_tree->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() { updateEnabled(); });
	m_stack->setCurrentWidget(m_tree);
	updateEnabled();
	emit titleChanged(titleText());
}

void ProjectWin::setModifiedFiles(const QSet<QString> &absPaths) {
	m_modified = absPaths;
	if (m_model) m_model->setModifiedFiles(absPaths);
}

void ProjectWin::refreshMainFile() {
	if (!m_model || !m_project) return;
	m_model->setMainFile(m_project->mainFile());
	// the name may have changed with it (project.json edited in a tab)
	emit titleChanged(titleText());
}

void ProjectWin::setCurrentFile(const QString &absPath) {
	if (!m_model) return;
	const QModelIndex idx = m_model->indexForPath(absPath);
	if (!idx.isValid()) {
		m_pendingCurrent = absPath;
		return;
	}
	m_pendingCurrent.clear();
	const QModelIndex root = m_tree->rootIndex();
	for (QModelIndex p = idx.parent(); p.isValid() && p != root; p = p.parent()) m_tree->expand(p);
	// through the selection model: QTreeView::setCurrentIndex() is the same,
	// but this says plainly that the focus is not touched
	m_tree->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	m_tree->scrollTo(idx);
}

QStringList ProjectWin::expandedFolders() const {
	QStringList out;
	if (m_model) collectExpanded(m_tree->rootIndex(), &out);
	return out;
}

void ProjectWin::collectExpanded(const QModelIndex &parent, QStringList *out) const {
	// a folder is only loaded once it has been opened, so walking the loaded
	// rows finds every open folder
	const int rows = m_model->rowCount(parent);
	for (int r = 0; r < rows; r++) {
		const QModelIndex idx = m_model->index(r, 0, parent);
		if (!m_model->isDir(idx) || !m_tree->isExpanded(idx)) continue;
		out->append(m_project->relative(m_model->filePath(idx)));
		collectExpanded(idx, out);
	}
}

void ProjectWin::setExpandedFolders(const QStringList &rel) {
	m_pendingExpand = QSet<QString>(rel.cbegin(), rel.cend());
	QTimer::singleShot(0, this, [this]() { applyPending(); });
}

void ProjectWin::expandTopLevelFolders() {
	m_pendingTopLevel = true;
	QTimer::singleShot(0, this, [this]() { applyPending(); });
}

void ProjectWin::applyPending() {
	if (!m_model || !m_project) return;
	// each folder is opened once, then forgotten, so one the user closes
	// again is not reopened when another folder finishes loading
	for (auto it = m_pendingExpand.begin(); it != m_pendingExpand.end(); ) {
		const QModelIndex idx = BasicProject::isValidRelativePath(*it)
			? m_model->indexForPath(m_project->root() + QLatin1Char('/') + *it) : QModelIndex();
		if (idx.isValid()) {
			m_tree->expand(idx);
			it = m_pendingExpand.erase(it);
		} else {
			++it;
		}
	}
	if (m_pendingTopLevel) {
		const QModelIndex root = m_tree->rootIndex();
		const int rows = m_model->rowCount(root);
		// nothing yet: the root itself has not been read
		if (rows > 0) {
			for (int r = 0; r < rows; r++) {
				const QModelIndex idx = m_model->index(r, 0, root);
				if (m_model->isDir(idx)) m_tree->expand(idx);
			}
			m_pendingTopLevel = false;
		}
	}
	if (!m_pendingCurrent.isEmpty()) setCurrentFile(m_pendingCurrent);
}

QString ProjectWin::pathAt(const QModelIndex &index) const {
	if (!m_model || !index.isValid()) return QString();
	return m_model->filePath(index);
}

void ProjectWin::activate(const QModelIndex &index, bool fromKeyboard) {
	const QString path = pathAt(index);
	if (path.isEmpty()) return;
	if (m_model->isDir(index)) {
		// a double-click opens and closes a folder by itself
		if (fromKeyboard) m_tree->setExpanded(index, !m_tree->isExpanded(index));
		return;
	}
	openPath(path);
}

void ProjectWin::openPath(const QString &path) {
	// While a program runs only a picture can be looked at: a tab, a sound
	// or another program would get in the way of the run.
	const bool can = m_host->canModifyFiles();
	switch (ProjectFileOps::kindOf(path)) {
		case ProjectFileOps::Kind::Folder:
			break;
		case ProjectFileOps::Kind::Program:
		case ProjectFileOps::Kind::Text:
			if (can) m_host->openInEditor(path);
			break;
		case ProjectFileOps::Kind::Image:
			previewImage(path);
			break;
		case ProjectFileOps::Kind::Sound:
			if (can) toggleSound(path);
			break;
		case ProjectFileOps::Kind::Other:
			if (can) openWithSystem(path);
			break;
	}
}

void ProjectWin::openWithSystem(const QString &path) {
	QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void ProjectWin::showInFileManager(const QString &path) {
	if (path.isEmpty()) return;
#if defined(Q_OS_WIN) && QT_CONFIG(process)
	// /select opens the folder with the item selected. The argument is
	// written out by hand: explorer wants /select,"path", and QProcess would
	// quote the whole of it instead.
	QProcess p;
	p.setProgram(QStringLiteral("explorer.exe"));
	p.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(path)));
	p.startDetached();
#elif defined(Q_OS_MACOS) && QT_CONFIG(process)
	QProcess::startDetached(QStringLiteral("open"), { QStringLiteral("-R"), path });
#else
	// there is no portable way to select an item in a Linux file manager:
	// open the folder it is in (or the project folder itself)
	const bool isRoot = m_project && BasicProject::samePath(path, m_project->root());
	QDesktopServices::openUrl(QUrl::fromLocalFile(isRoot ? path : QFileInfo(path).absolutePath()));
#endif
}

void ProjectWin::previewImage(const QString &path) {
	if (!m_preview) {
		m_preview = new AssetPreview(this);
		connect(m_preview, &AssetPreview::insertPathRequested, this, [this](const QString &rel) {
			if (m_host->canModifyFiles()) m_host->insertAtCursor(QLatin1Char('"') + rel + QLatin1Char('"'));
		});
	}
	m_preview->setInsertEnabled(m_host->canModifyFiles());
	m_preview->showImage(path, relativePath(path));
}

void ProjectWin::toggleSound(const QString &path) {
	// a second double-click stops it; another sound stops the first
	const bool same = BasicProject::samePath(m_playing, path);
	stopSound();
	if (same) return;
	if (!m_player) {
		// Qt Multimedia straight, not the interpreter's sound system: this is
		// the IDE listening to a file, not a program making a noise
		m_player = new QMediaPlayer(this);
		m_audio = new QAudioOutput(this);
		m_player->setAudioOutput(m_audio);
		connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
			if (status == QMediaPlayer::EndOfMedia) stopSound();
		});
		// in the status bar, not a dialog: a sound that will not play is not
		// worth stopping the student for
		connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &message) {
			if (m_playing.isEmpty()) return;
			emit statusMessage(tr("%1 could not be played: %2").arg(relativePath(m_playing), message));
			stopSound();
		});
	}
	m_playing = path;
	if (m_model) m_model->setPlayingFile(path);
	m_player->setSource(QUrl::fromLocalFile(path));
	m_player->play();
	emit statusMessage(tr("Playing %1. Double-click it again to stop.").arg(relativePath(path)));
}

void ProjectWin::stopSound() {
	if (m_playing.isEmpty()) return;
	m_playing.clear();
	if (m_model) m_model->setPlayingFile(QString());
	if (m_player) {
		m_player->stop();
		m_player->setSource(QUrl());
	}
}

QStringList ProjectWin::selectedPaths() const {
	QStringList paths;
	if (!m_model || !m_tree->selectionModel()) return paths;
	const QModelIndexList rows = m_tree->selectionModel()->selectedRows(0);
	for (const QModelIndex &idx : rows) paths << m_model->filePath(idx);
	return paths;
}

QString ProjectWin::relativePath(const QString &absPath) const {
	// as a program writes it: '/'-separated, from the project folder
	return m_project ? m_project->relative(absPath) : absPath;
}

void ProjectWin::copyRelativePaths() {
	QStringList rel;
	for (const QString &p : selectedPaths()) rel << relativePath(p);
	if (!rel.isEmpty()) QApplication::clipboard()->setText(rel.join(QLatin1Char('\n')));
}

void ProjectWin::insertPaths() {
	if (!m_host->canModifyFiles()) return;
	QStringList quoted;
	for (const QString &p : selectedPaths()) quoted << QLatin1Char('"') + relativePath(p) + QLatin1Char('"');
	if (!quoted.isEmpty()) m_host->insertAtCursor(quoted.join(QLatin1Char('\n')));
}

void ProjectWin::showContextMenu(const QPoint &pos) {
	if (!m_model || !m_project) return;
	// A right click acts on what it is on, as in a file manager: an item
	// that is not selected becomes the selection; empty space clears it,
	// and the menu is then the project folder's.
	const QModelIndex idx = m_tree->indexAt(pos);
	if (idx.isValid()) {
		if (!m_tree->selectionModel()->isSelected(idx))
			m_tree->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	} else {
		m_tree->clearSelection();
	}
	updateEnabled();
	const bool onFile = idx.isValid() && !m_model->isDir(idx);
	const bool onFolder = idx.isValid() && !onFile;

	QMenu menu(this);
	// for the reason Rename and Delete are off on project.json
	menu.setToolTipsVisible(true);
	if (onFile) {
		menu.addAction(m_actOpen);
		menu.addAction(m_actOpenSystem);
		menu.addAction(m_actShowIn);
		menu.addSeparator();
		menu.addAction(m_actInsertPath);
		menu.addAction(m_actCopyPath);
		if (ProjectFileOps::kindOf(m_model->filePath(idx)) == ProjectFileOps::Kind::Program) {
			menu.addSeparator();
			menu.addAction(m_actSetMain);
		}
	} else {
		menu.addAction(m_actNewModule);
		menu.addAction(m_actNewFolder);
		menu.addAction(m_actAddFiles);
		menu.addAction(m_actShowIn);
		// the project folder has no path of its own to copy
		if (onFolder) menu.addAction(m_actCopyPath);
	}
	// the project folder itself is not renamed or deleted from here
	if (idx.isValid()) {
		menu.addSeparator();
		menu.addAction(m_actRename);
		menu.addAction(m_actDelete);
	}
	menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

bool ProjectWin::eventFilter(QObject *watched, QEvent *event) {
	if (m_tree && (watched == m_tree || watched == m_tree->viewport()) && dropFromOutside(watched, event)) return true;
	if (watched == m_tree && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
		QKeyEvent *ke = static_cast<QKeyEvent *>(event);
		const bool enter = (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && ke->modifiers() == Qt::NoModifier;
		const bool copy = ke->matches(QKeySequence::Copy);
		const bool rename = ke->key() == Qt::Key_F2 && ke->modifiers() == Qt::NoModifier;
		const bool del = ke->matches(QKeySequence::Delete);
		if (enter || copy || rename || del) {
			if (event->type() == QEvent::ShortcutOverride) {
				// ours, not the window's: deliver it to the tree as a key press
				event->accept();
				return true;
			}
			updateEnabled();
			if (enter) activate(m_tree->currentIndex(), true);
			else if (copy) copyRelativePaths();
			else if (rename && m_actRename->isEnabled()) renameSelected();
			else if (del && m_actDelete->isEnabled()) deleteSelected();
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}

// --- New, Add, Rename, Delete ------------------------------------------------
//
// Every change goes through ProjectFileOps, which holds the rules; what is
// here is the asking. Open tabs are the IDE's business: m_host is told before
// (prepareFilesForChange) and after (filesMoved, filesDeleted). The tree sees
// the changes on its own, through QFileSystemModel's watcher.
//
// None of it can run while a program does (canModifyFiles()), so the
// program root FileSecurity fixed at the start of the run never sees a file
// move under it.
//
// The dialogs here are modal (exec()): the Project window is desktop only
// (it is never shown in the browser build, where exec() cannot return).

QString ProjectWin::targetFolder() const {
	const QStringList sel = selectedPaths();
	if (sel.size() == 1 && QFileInfo(sel.first()).isDir()) return sel.first();
	return m_project ? m_project->root() : QString();
}

void ProjectWin::showError(const QString &title, const QString &message) {
	QMessageBox::warning(this, title, message, QMessageBox::Ok, QMessageBox::Ok);
}

void ProjectWin::selectPath(const QString &absPath, bool expand) {
	// the model may not have the new item yet: setCurrentFile() keeps it and
	// tries again as the folder is read
	setCurrentFile(absPath);
	if (expand) setExpandedFolders(QStringList() << relativePath(absPath));
}

QString ProjectWin::askName(const QString &title, const QString &label, const QString &dir,
                            const QString &initial, const QString &current) {
	QDialog dialog(this);
	dialog.setWindowTitle(title);
	QVBoxLayout *layout = new QVBoxLayout(&dialog);
	layout->addWidget(new QLabel(label));
	QLineEdit *edit = new QLineEdit(initial);
	layout->addWidget(edit);
	QLabel *problem = new QLabel();
	problem->setWordWrap(true);
	QPalette pal = problem->palette();
	pal.setColor(QPalette::WindowText, QColor(200, 30, 30));
	problem->setPalette(pal);
	// room for three lines from the start: the dialog does not grow as the
	// message changes, so a longer one would be cut off
	problem->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	problem->setMinimumHeight(problem->fontMetrics().lineSpacing() * 3);
	layout->addWidget(problem);
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	dialog.setMinimumWidth(360);

	auto check = [&]() {
		const QString name = edit->text();
		QString why = ProjectFileOps::validateName(name);
		// the name being renamed is not a clash with itself, and neither is
		// a change of its case alone where case does not count
		const bool itself = !current.isEmpty()
			&& name.compare(current, BasicProject::caseInsensitiveFs() ? Qt::CaseInsensitive : Qt::CaseSensitive) == 0;
		if (why.isEmpty() && !itself && ProjectFileOps::existsLike(dir, name))
			why = tr("There is already a file or folder called '%1' here.").arg(name);
		if (why.isEmpty() && name == current) why = QStringLiteral(" ");	// unchanged: nothing to do
		problem->setText(why.trimmed());
		buttons->button(QDialogButtonBox::Ok)->setEnabled(why.isEmpty());
	};
	connect(edit, &QLineEdit::textChanged, &dialog, check);
	check();
	// the name without its extension, ready to type over
	const int dot = initial.lastIndexOf(QLatin1Char('.'));
	if (dot > 0 && !QFileInfo(dir + QLatin1Char('/') + initial).isDir()) edit->setSelection(0, dot);
	else edit->selectAll();
	if (dialog.exec() != QDialog::Accepted) return QString();
	return edit->text();
}

void ProjectWin::newModule() {
	if (!m_project || !m_host->canModifyFiles()) return;
	// on empty space a module goes where modules go (made if need be), not
	// into the project folder itself
	const QStringList sel = selectedPaths();
	const QString dir = sel.isEmpty() ? m_project->folder(QStringLiteral("modules")) : targetFolder();
	// asked without the .kbs, which is added; the check is of the final name
	QString name;
	for (QString initial = QStringLiteral("module.kbs"); ; ) {
		name = askName(tr("New Module"), tr("Name of the new module:"), dir,
		               ProjectFileOps::uniqueName(dir, initial));
		if (name.isEmpty()) return;
		if (!name.endsWith(QLatin1String(".kbs"), Qt::CaseInsensitive)) name += QStringLiteral(".kbs");
		const QString why = ProjectFileOps::existsLike(dir, name)
			? tr("There is already a file or folder called '%1' here.").arg(name) : ProjectFileOps::validateName(name);
		if (why.isEmpty()) break;
		showError(tr("New Module"), why);
		initial = name;
	}
	const QString path = dir + QLatin1Char('/') + name;
	// INCLUDE finds a file of the modules folder by its name alone; from
	// anywhere else the path starts at the project folder
	const bool inModules = BasicProject::samePath(dir, m_project->folder(QStringLiteral("modules")));
	const QString includeName = inModules ? name : relativePath(path);
	const QString text = QStringLiteral("# %1 %2 ").arg(name).arg(QChar(0x2014))
		+ tr("module of %1").arg(m_project->name()) + QLatin1Char('\n')
		+ QStringLiteral("# ") + tr("Include it from another file with:") + QStringLiteral("  include \"%1\"\n\n").arg(includeName);
	const ProjectFileOps::Result r = ProjectFileOps::createFile(*m_project, path, text.toUtf8());
	if (!r.ok) {
		showError(tr("New Module"), r.error);
		return;
	}
	m_host->openInEditor(path);
	selectPath(path, false);
}

void ProjectWin::newFolder() {
	if (!m_project || !m_host->canModifyFiles()) return;
	const QString dir = targetFolder();
	const QString name = askName(tr("New Folder"), tr("Name of the new folder:"), dir,
	                             ProjectFileOps::uniqueName(dir, tr("New Folder")));
	if (name.isEmpty()) return;
	const QString path = dir + QLatin1Char('/') + name;
	const ProjectFileOps::Result r = ProjectFileOps::createFolder(*m_project, path);
	if (!r.ok) {
		showError(tr("New Folder"), r.error);
		return;
	}
	selectPath(path, true);
}

QString ProjectWin::folderForKind(const QString &file) const {
	switch (ProjectFileOps::kindOf(file)) {
		case ProjectFileOps::Kind::Image:
		case ProjectFileOps::Kind::Sound:
			return m_project->folder(QStringLiteral("assets"));
		case ProjectFileOps::Kind::Program:
			return m_project->folder(QStringLiteral("modules"));
		case ProjectFileOps::Kind::Text:
			if (QFileInfo(file).suffix().compare(QLatin1String("md"), Qt::CaseInsensitive) == 0)
				return m_project->folder(QStringLiteral("docs"));
			return m_project->root();
		default:
			return m_project->root();
	}
}

ProjectFileOps::ConflictPolicy ProjectWin::conflictAsker() {
	// shared by every call of the one policy: "apply to all" sticks
	auto remembered = std::make_shared<int>(-1);
	return [this, remembered](const QString &existing) {
		if (*remembered >= 0) return ProjectFileOps::Choice(*remembered);
		const QFileInfo fi(existing);
		const QString folder = relativePath(fi.absolutePath());
		const QString where = (folder.isEmpty() || folder == QLatin1String(".")) ? tr("the project folder") : folder;
		QMessageBox box(QMessageBox::Question, tr("Name in use"),
			(fi.isDir() ? tr("There is already a folder called '%1' in %2.") : tr("There is already a file called '%1' in %2."))
				.arg(fi.fileName(), where),
			QMessageBox::NoButton, this);
		QPushButton *replace = box.addButton(tr("Replace"), QMessageBox::DestructiveRole);
		QPushButton *keepBoth = box.addButton(tr("Keep Both"), QMessageBox::AcceptRole);
		QPushButton *skip = box.addButton(tr("Skip"), QMessageBox::RejectRole);
		QPushButton *cancel = box.addButton(QMessageBox::Cancel);
		box.setDefaultButton(keepBoth);
		box.setEscapeButton(cancel);
		QCheckBox *all = new QCheckBox(tr("Apply to all"));
		box.setCheckBox(all);
		box.exec();
		ProjectFileOps::Choice c = ProjectFileOps::Choice::Cancel;
		if (box.clickedButton() == replace) c = ProjectFileOps::Choice::Replace;
		else if (box.clickedButton() == keepBoth) c = ProjectFileOps::Choice::KeepBoth;
		else if (box.clickedButton() == skip) c = ProjectFileOps::Choice::Skip;
		if (c != ProjectFileOps::Choice::Cancel && all->isChecked()) *remembered = int(c);
		return c;
	};
}

void ProjectWin::copyIntoProject(const QStringList &sources, const QString &targetDir, bool routeByKind) {
	if (!m_project || !m_host->canModifyFiles() || sources.isEmpty()) return;
	// Copied, never moved: a student must not lose a file from their Desktop
	// by adding it. A file already in the project would only be duplicated
	// in place; moving it is what dragging inside the tree is for.
	QStringList inside;
	QMap<QString, QStringList> byTarget;		// in a stable order
	for (const QString &s : sources) {
		if (m_project->contains(s)) {
			inside << relativePath(s);
			continue;
		}
		// a folder dropped by mistake (a whole Documents folder) is refused
		// before a single file is copied
		if (QFileInfo(s).isDir()) {
			const int maxFiles = 500;
			const qint64 maxBytes = qint64(200) * 1024 * 1024;
			int files = 0;
			qint64 bytes = 0;
			QDirIterator it(s, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
			while (it.hasNext() && files <= maxFiles && bytes <= maxBytes) {
				it.next();
				files++;
				bytes += it.fileInfo().size();
			}
			if (files > maxFiles || bytes > maxBytes) {
				showError(tr("Add Files"), tr("The folder '%1' is too big to add to a project: a folder may hold at most %2 files and %3 MB.")
					.arg(QFileInfo(s).fileName()).arg(maxFiles).arg(maxBytes / (1024 * 1024)));
				continue;
			}
		}
		byTarget[routeByKind ? folderForKind(s) : targetDir] << s;
	}
	if (!inside.isEmpty()) {
		showError(tr("Add Files"), tr("These are already in the project:") + QStringLiteral("\n") + inside.join(QLatin1Char('\n'))
			+ QStringLiteral("\n\n") + tr("To move a file inside the project, drag it onto a folder in the Project window."));
	}
	const ProjectFileOps::ConflictPolicy policy = conflictAsker();
	QString last;
	for (auto it = byTarget.cbegin(); it != byTarget.cend(); ++it) {
		const ProjectFileOps::Result r = ProjectFileOps::copyInto(*m_project, it.value(), it.key(), policy);
		if (!r.created.isEmpty()) last = r.created.last();
		if (!r.ok) {
			showError(tr("Add Files"), r.error);
			break;
		}
		if (r.cancelled) break;
	}
	if (!last.isEmpty()) selectPath(last, false);
}

void ProjectWin::moveIntoFolder(const QStringList &sources, const QString &targetDir) {
	if (!m_project || !m_host->canModifyFiles() || sources.isEmpty()) return;
	// The names taken in the target are asked about first, before anything
	// is saved or moved: a Cancel there leaves everything as it was. What a
	// Replace removes is then closed like a deleted file.
	const ProjectFileOps::ConflictPolicy ask = conflictAsker();
	QHash<QString, ProjectFileOps::Choice> choices;		// existing path -> choice
	QStringList replaced;
	for (const QString &s : sources) {
		if (BasicProject::samePath(QFileInfo(s).absolutePath(), targetDir)) continue;
		const QString name = QFileInfo(s).fileName();
		if (!ProjectFileOps::existsLike(targetDir, name)) continue;
		const QString existing = targetDir + QLatin1Char('/') + name;
		const ProjectFileOps::Choice c = ask(existing);
		if (c == ProjectFileOps::Choice::Cancel) return;
		choices.insert(BasicProject::canonical(existing), c);
		if (c == ProjectFileOps::Choice::Replace) replaced << existing;
	}
	if (!replaced.isEmpty() && !m_host->prepareFilesForChange(replaced, true)) return;
	if (!m_host->prepareFilesForChange(sources, false)) {
		m_host->filesMoved(QHash<QString, QString>());		// watched again
		return;
	}
	const ProjectFileOps::Result r = ProjectFileOps::move(*m_project, sources, targetDir,
		[&choices](const QString &existing) {
			return choices.value(BasicProject::canonical(existing), ProjectFileOps::Choice::Cancel);
		});
	// tabs of what was replaced go first; a moved tab may take the same path
	if (!replaced.isEmpty()) m_host->filesDeleted(replaced);
	m_host->filesMoved(r.moved);
	if (!r.ok) showError(tr("Move"), r.error);
	if (!r.created.isEmpty()) selectPath(r.created.last(), false);
}

QString ProjectWin::droppedProject(const QMimeData *mime) {
	if (!mime || !mime->hasUrls() || mime->urls().size() != 1) return QString();
	const QString path = mime->urls().first().toLocalFile();
	return (!path.isEmpty() && BasicProject::isProjectPath(path)) ? path : QString();
}

bool ProjectWin::dropFromOutside(QObject *watched, QEvent *event) {
	if (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove && event->type() != QEvent::Drop)
		return false;
	// DragEnter and DragMove events are drop events too
	QDropEvent *de = static_cast<QDropEvent *>(event);
	const QMimeData *mime = de->mimeData();
	// a drag of the tree's own items is the view's and the model's
	if (!mime || mime->hasFormat(ProjectTreeModel::PathsMimeType)) return false;
	QStringList files;
	for (const QUrl &url : mime->urls())
		if (url.isLocalFile()) files << QDir::cleanPath(url.toLocalFile());
	if (files.isEmpty()) return false;
	// Taken here, whatever happens, so it never goes on to MainWindow,
	// which would open the file (and stop a running program to do it).
	if (!m_model || !m_project || !m_host->canModifyFiles() || !(de->possibleActions() & Qt::CopyAction)) {
		de->setDropAction(Qt::IgnoreAction);
		de->accept();
		return true;
	}
	// Always a copy, even with Shift held: told it was a move, the
	// program the files came from would delete them.
	de->setDropAction(Qt::CopyAction);
	de->accept();
	if (event->type() != QEvent::Drop) return true;
	// on a folder: into it; on a file: into its folder; on empty space:
	// each to the folder for its kind
	QPoint pos = de->position().toPoint();
	if (watched != m_tree->viewport()) pos = m_tree->viewport()->mapFrom(m_tree, pos);
	const QModelIndex idx = m_tree->indexAt(pos);
	const bool onEmptySpace = !idx.isValid();
	const QString target = onEmptySpace ? m_project->root() : m_model->dropFolder(idx);
	// after the drop: the other program waits until it returns
	QTimer::singleShot(0, this, [this, files, target, onEmptySpace]() { copyIntoProject(files, target, onEmptySpace); });
	return true;
}

void ProjectWin::dragEnterEvent(QDragEnterEvent *event) {
	if (!m_project && !m_running && !droppedProject(event->mimeData()).isEmpty()) {
		event->setDropAction(Qt::CopyAction);
		event->accept();
		return;
	}
	// anything else goes on to the main window
	event->ignore();
}

void ProjectWin::dragMoveEvent(QDragMoveEvent *event) {
	if (!m_project && !m_running && !droppedProject(event->mimeData()).isEmpty()) {
		event->setDropAction(Qt::CopyAction);
		event->accept();
		return;
	}
	event->ignore();
}

void ProjectWin::dropEvent(QDropEvent *event) {
	const QString path = droppedProject(event->mimeData());
	if (m_project || m_running || path.isEmpty()) {
		event->ignore();
		return;
	}
	event->setDropAction(Qt::CopyAction);
	event->accept();
	QTimer::singleShot(0, this, [this, path]() { m_host->requestOpenProject(path); });
}

void ProjectWin::addExistingFiles() {
	if (!m_project || !m_host->canModifyFiles()) return;
	const bool onEmptySpace = selectedPaths().isEmpty();
	const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add Existing Files"),
		QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
	if (files.isEmpty()) return;
	// on empty space each file goes to the folder for its kind
	copyIntoProject(files, targetFolder(), onEmptySpace);
}

void ProjectWin::renameSelected() {
	const QStringList sel = selectedPaths();
	if (!m_project || !m_host->canModifyFiles() || sel.size() != 1) return;
	const QString path = sel.first();
	if (BasicProject::samePath(path, m_project->manifestPath())) return;
	const QFileInfo fi(path);
	const QString oldName = fi.fileName();
	const QString name = askName(fi.isDir() ? tr("Rename Folder") : tr("Rename File"), tr("New name:"),
	                             fi.absolutePath(), oldName, oldName);
	if (name.isEmpty() || name == oldName) return;
	if (!fi.isDir() && oldName.endsWith(QLatin1String(".kbs"), Qt::CaseInsensitive)
			&& !name.endsWith(QLatin1String(".kbs"), Qt::CaseInsensitive)) {
		if (QMessageBox::question(this, tr("Rename File"),
				tr("'%1' does not end in .kbs. It will no longer be treated as a program. Rename it anyway?").arg(name),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
			return;
	}
	if (!m_host->prepareFilesForChange(QStringList() << path, false)) return;
	const ProjectFileOps::Result r = ProjectFileOps::rename(*m_project, path, name);
	// called even when it failed (with nothing moved): the IDE watches the
	// files it had stopped watching for the operation again
	m_host->filesMoved(r.moved);
	if (!r.ok) {
		showError(tr("Rename"), r.error);
		return;
	}
	selectPath(fi.absolutePath() + QLatin1Char('/') + name, false);
}

void ProjectWin::deleteSelected() {
	const QStringList sel = selectedPaths();
	if (!m_project || !m_host->canModifyFiles() || sel.isEmpty()) return;
	for (const QString &p : sel) {
		if (BasicProject::samePath(p, m_project->manifestPath())) return;
	}
	// what is going, in words, and whether main goes with it
	const Qt::CaseSensitivity cs = BasicProject::caseInsensitiveFs() ? Qt::CaseInsensitive : Qt::CaseSensitive;
	const QString mainFile = BasicProject::canonical(m_project->mainFile());
	bool hitsMain = false;
	for (const QString &p : sel) {
		const QString c = BasicProject::canonical(p);
		if (c.compare(mainFile, cs) == 0 || mainFile.startsWith(c + QLatin1Char('/'), cs)) hitsMain = true;
	}
	QString question;
	if (sel.size() == 1) {
		const QFileInfo fi(sel.first());
		if (fi.isDir()) {
			int files = 0;
			QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
			while (it.hasNext()) { it.next(); files++; }
			question = files == 0 ? tr("Move the empty folder '%1' to the trash?").arg(fi.fileName())
				: tr("Move the folder '%1' and its %n file(s) to the trash?", "", files).arg(fi.fileName());
		} else {
			question = tr("Move '%1' to the trash?").arg(fi.fileName());
		}
	} else {
		question = tr("Move these %n items to the trash?", "", sel.size());
	}
	if (hitsMain) question += QStringLiteral("\n\n") + tr("The project will have no main file until you choose a new one.");
	if (QMessageBox::question(this, tr("Delete"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		return;
	if (!m_host->prepareFilesForChange(sel, true)) return;

	ProjectFileOps::Result r = ProjectFileOps::moveToTrash(*m_project, sel);
	QStringList removed = r.removed;
	if (!r.ok) {
		// Some Linux desktops and network drives have no trash. Deleting for
		// good is then asked again, separately, with Cancel the default.
		QStringList rest;
		for (const QString &p : sel) {
			if (!removed.contains(p)) rest << p;
		}
		QMessageBox box(QMessageBox::Warning, tr("Delete"),
			r.error + QStringLiteral("\n\n") + tr("The trash is not available here. Delete permanently? This cannot be undone."),
			QMessageBox::NoButton, this);
		QPushButton *del = box.addButton(tr("Delete Permanently"), QMessageBox::DestructiveRole);
		QPushButton *cancel = box.addButton(QMessageBox::Cancel);
		box.setDefaultButton(cancel);
		box.setEscapeButton(cancel);
		box.exec();
		if (box.clickedButton() == del) {
			const ProjectFileOps::Result r2 = ProjectFileOps::removePermanently(*m_project, rest);
			removed << r2.removed;
			if (!r2.ok) showError(tr("Delete"), r2.error);
		}
	}
	// Main is left in project.json even if it went: Run asks for a new one
	// (MainWindow::askForNewProjectMain()). The rest, kept, are watched again.
	m_host->filesDeleted(removed);
	m_host->filesMoved(QHash<QString, QString>());
}

void ProjectWin::setRunState(int state) {
	m_running = (state != RUNSTATESTOP);
	// the program may make its own sounds
	if (m_running) stopSound();
	updateEnabled();
}

void ProjectWin::updateEnabled() {
	// While a program runs the tree can still be browsed and pictures looked
	// at; anything that changes files, opens tabs or writes into the program
	// is off (and asks m_host->canModifyFiles() again as it happens).
	m_newButton->setEnabled(!m_running);
	m_openButton->setEnabled(!m_running);
	const bool can = !m_running && m_host->canModifyFiles() && m_model;
	// nothing dragged out to a read-only editor, and nothing dropped in
	if (m_model) m_model->setDragDropEnabled(can);
	const QStringList sel = selectedPaths();
	const QString one = sel.size() == 1 ? sel.first() : QString();
	const ProjectFileOps::Kind kind = one.isEmpty() ? ProjectFileOps::Kind::Folder : ProjectFileOps::kindOf(one);
	const bool isFile = !one.isEmpty() && kind != ProjectFileOps::Kind::Folder;
	m_actOpen->setEnabled(isFile && (can || kind == ProjectFileOps::Kind::Image));
	m_actOpenSystem->setEnabled(isFile);
	m_actShowIn->setEnabled(m_model != nullptr);
	m_actInsertPath->setEnabled(can && !sel.isEmpty());
	m_actCopyPath->setEnabled(!sel.isEmpty());
	m_actSetMain->setEnabled(can && kind == ProjectFileOps::Kind::Program && m_project
		&& !BasicProject::samePath(one, m_project->mainFile()));
	m_actNewModule->setEnabled(can && (sel.isEmpty() || (!one.isEmpty() && !isFile)));
	m_actNewFolder->setEnabled(m_actNewModule->isEnabled());
	m_actAddFiles->setEnabled(m_actNewModule->isEnabled());
	// project.json holds the settings: it stays where it is, as it is
	bool hasManifest = false;
	for (const QString &p : sel) {
		if (m_project && BasicProject::samePath(p, m_project->manifestPath())) hasManifest = true;
	}
	const QString manifestTip = hasManifest
		? tr("project.json holds the project's settings, so it cannot be renamed or deleted.") : QString();
	m_actRename->setEnabled(can && !one.isEmpty() && !hasManifest);
	m_actDelete->setEnabled(can && !sel.isEmpty() && !hasManifest);
	m_actRename->setToolTip(manifestTip);
	m_actDelete->setToolTip(manifestTip);
	if (m_preview) m_preview->setInsertEnabled(can);
}

void ProjectWin::applyTheme() {
	// Painted from EditorTheme like Variable Watch, so View/Theme reaches the
	// tree and the empty state too.
	const EditorTheme &theme = EditorTheme::current();
	m_tree->setStyleSheet(theme.paneStyleSheet("QTreeView"));
	m_emptyPage->setStyleSheet(theme.paneStyleSheet("QWidget#projectEmptyPage") +
		"QLabel { color:" + theme.foreground.name() + "; }");
}
