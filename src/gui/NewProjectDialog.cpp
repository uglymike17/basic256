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

#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

#include "NewProjectDialog.h"
#include "BasicProject.h"
#include "Settings.h"

// Red that is readable on both the light and the dark editor themes.
static const char *messageStyle = "color: #d03030;";

NewProjectDialog::NewProjectDialog(QWidget *parent) : QDialog(parent) {
	setAttribute(Qt::WA_DeleteOnClose);
	setWindowTitle(tr("New Project"));

	QVBoxLayout *layout = new QVBoxLayout(this);
	QFormLayout *form = new QFormLayout();
	layout->addLayout(form);

	// Name, with the reason it cannot be used right under it, updated as it
	// is typed -- so the rules (BasicProject::nameProblem) never have to be
	// listed up front.
	nameEdit = new QLineEdit(this);
	nameEdit->setMaxLength(64);
	nameMessage = new QLabel(this);
	nameMessage->setStyleSheet(messageStyle);
	nameMessage->setWordWrap(true);
	QVBoxLayout *nameBox = new QVBoxLayout();
	nameBox->setSpacing(2);
	nameBox->addWidget(nameEdit);
	nameBox->addWidget(nameMessage);
	// A row whose field is a layout gets no buddy from addRow(QString, ...),
	// and a QLabel without a buddy shows its '&' as text. These three rows
	// make their label themselves and point it at the widget that takes
	// the focus, so Alt+N, Alt+L and Alt+T work and the '&' is hidden.
	QLabel *nameLabel = new QLabel(tr("Project &name:"), this);
	nameLabel->setBuddy(nameEdit);
	form->addRow(nameLabel, nameBox);

	// Location: where the last project was made, or the first time a
	// "BASIC-256 Projects" folder in Documents -- made by create() when the
	// first project goes in it, not here, so cancelling leaves nothing behind.
	SETTINGS;
	QString location = settings.value(SETTINGSPROJECTSLASTLOCATION).toString();
	if (location.isEmpty())
		location = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/BASIC-256 Projects");
	locationEdit = new QLineEdit(QDir::toNativeSeparators(location), this);
	locationButton = new QPushButton(tr("&Browse..."), this);
	QHBoxLayout *locationBox = new QHBoxLayout();
	locationBox->addWidget(locationEdit, 1);
	locationBox->addWidget(locationButton);
	QLabel *locationLabel = new QLabel(tr("&Location:"), this);
	locationLabel->setBuddy(locationEdit);
	form->addRow(locationLabel, locationBox);

	// The ids are the folder names under resources/templates.
	templateCombo = new QComboBox(this);
	templateCombo->addItem(tr("Empty"), QStringLiteral("empty"));
	templateCombo->addItem(tr("Multi-module"), QStringLiteral("multimodule"));
	templateCombo->addItem(tr("Game with assets"), QStringLiteral("game"));
	templateDescription = new QLabel(this);
	templateDescription->setWordWrap(true);
	QVBoxLayout *templateBox = new QVBoxLayout();
	templateBox->setSpacing(2);
	templateBox->addWidget(templateCombo);
	templateBox->addWidget(templateDescription);
	QLabel *templateLabel = new QLabel(tr("&Template:"), this);
	templateLabel->setBuddy(templateCombo);
	form->addRow(templateLabel, templateBox);

	targetEdit = new QLineEdit(this);
	targetEdit->setReadOnly(true);
	targetEdit->setFocusPolicy(Qt::ClickFocus);   // selectable for copying, not a Tab stop
	form->addRow(tr("Will create:"), targetEdit);

	errorMessage = new QLabel(this);
	errorMessage->setStyleSheet(messageStyle);
	errorMessage->setWordWrap(true);
	layout->addWidget(errorMessage);

	buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	layout->addWidget(buttons);

	connect(nameEdit, &QLineEdit::textChanged, this, &NewProjectDialog::validate);
	connect(locationEdit, &QLineEdit::textChanged, this, &NewProjectDialog::validate);
	connect(templateCombo, &QComboBox::currentIndexChanged, this, &NewProjectDialog::validate);
	connect(locationButton, &QPushButton::clicked, this, &NewProjectDialog::chooseLocation);
	connect(buttons, &QDialogButtonBox::accepted, this, &NewProjectDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &NewProjectDialog::reject);

	nameEdit->setFocus();
	validate();
	resize(520, sizeHint().height());
}

QString NewProjectDialog::targetPath() const {
	const QString location = locationEdit->text().trimmed();
	if (location.isEmpty() || nameEdit->text().isEmpty()) return QString();
	return QDir::cleanPath(QDir(QDir::fromNativeSeparators(location)).absoluteFilePath(nameEdit->text()));
}

void NewProjectDialog::validate() {
	static const char *descriptions[] = {
		QT_TR_NOOP("A main file that prints a greeting, and a Documentation folder for notes."),
		QT_TR_NOOP("A main file that includes a module from the Modules folder and uses its function."),
		QT_TR_NOOP("A ball you move with the arrow keys, with its picture and sound in the Assets folder.")
	};
	const int t = templateCombo->currentIndex();
	templateDescription->setText(t >= 0 && t < 3 ? tr(descriptions[t]) : QString());

	// A message about the name is only shown once something has been typed:
	// "Type a name" in red on a dialog that has just opened reads as a
	// complaint about something the user has not done yet.
	const QString name = nameEdit->text();
	const QString problem = BasicProject::nameProblem(name);
	nameMessage->setText(name.isEmpty() ? QString() : problem);
	nameMessage->setVisible(!nameMessage->text().isEmpty());

	const QString target = problem.isEmpty() ? targetPath() : QString();
	targetEdit->setText(QDir::toNativeSeparators(target));

	// The same checks create() makes, so OK is only offered when it can work.
	// An empty folder is accepted: it may have been made for the project by hand.
	QString error;
	if (locationEdit->text().trimmed().isEmpty()) {
		error = tr("Choose a location for the project.");
	} else if (!target.isEmpty()) {
		const QFileInfo fi(target);
		if (fi.exists() && !fi.isDir())
			error = tr("%1 already exists and is not a folder.").arg(QDir::toNativeSeparators(target));
		else if (fi.isDir() && !QDir(target).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
			error = tr("The folder %1 already exists and is not empty.").arg(QDir::toNativeSeparators(target));
	}
	errorMessage->setText(error);
	errorMessage->setVisible(!error.isEmpty());

	buttons->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty() && !target.isEmpty() && error.isEmpty());
}

void NewProjectDialog::chooseLocation() {
	// The folder may not exist yet (the first-time default does not), so the
	// chooser starts in the nearest folder above it that does.
	QString start = QDir::fromNativeSeparators(locationEdit->text().trimmed());
	while (!start.isEmpty() && !QFileInfo(start).isDir()) {
		const QString up = QFileInfo(start).absolutePath();
		if (up == start) { start.clear(); break; }
		start = up;
	}
	if (start.isEmpty()) start = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

	QFileDialog *chooser = new QFileDialog(this, tr("Choose where to create the project"), start);
	chooser->setAttribute(Qt::WA_DeleteOnClose);
	chooser->setFileMode(QFileDialog::Directory);
	chooser->setOption(QFileDialog::ShowDirsOnly, true);
	connect(chooser, &QFileDialog::fileSelected, this, [this](const QString &dir) {
		if (!dir.isEmpty()) locationEdit->setText(QDir::toNativeSeparators(dir));
	});
	chooser->open();
}

void NewProjectDialog::accept() {
	validate();
	if (!buttons->button(QDialogButtonBox::Ok)->isEnabled()) return;   // Enter on invalid input

	const QString location = QDir::fromNativeSeparators(locationEdit->text().trimmed());
	QString error;
	const QString root = BasicProject::create(location, nameEdit->text(),
		templateCombo->currentData().toString(), &error);
	if (root.isEmpty()) {
		// Stay open, with everything as typed, so the user can pick another
		// location or name and try again.
		errorMessage->setText(error);
		errorMessage->setVisible(true);
		return;
	}

	SETTINGS;
	settings.setValue(SETTINGSPROJECTSLASTLOCATION, QDir::cleanPath(QDir(location).absolutePath()));
	// Close first: opening the project may ask whether to save the one that is
	// open now, and that question should not sit on top of this dialog.
	// WA_DeleteOnClose only deletes later, from the event loop, so emitting
	// after accept() is safe.
	QDialog::accept();
	emit projectCreated(root);
}
