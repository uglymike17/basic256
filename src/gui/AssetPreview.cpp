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

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

#include "AssetPreview.h"

static const QSize maxShown(480, 360);

AssetPreview::AssetPreview(QWidget *parent) : QDialog(parent) {
	setWindowTitle(tr("Picture"));
	QVBoxLayout *layout = new QVBoxLayout(this);

	m_image = new QLabel();
	m_image->setAlignment(Qt::AlignCenter);
	m_image->setMinimumSize(160, 120);
	layout->addWidget(m_image, 1);

	m_info = new QLabel();
	m_info->setAlignment(Qt::AlignCenter);
	m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addWidget(m_info);

	QDialogButtonBox *buttons = new QDialogButtonBox();
	m_copyButton = buttons->addButton(tr("Copy Path"), QDialogButtonBox::ActionRole);
	m_insertButton = buttons->addButton(tr("Insert Path at Cursor"), QDialogButtonBox::ActionRole);
	QPushButton *closeButton = buttons->addButton(QDialogButtonBox::Close);
	layout->addWidget(buttons);

	// the path as a program writes it: '/'-separated and relative to the
	// project folder, without quotes on the clipboard, with them in the code
	connect(m_copyButton, &QPushButton::clicked, this, [this]() {
		QApplication::clipboard()->setText(m_relPath);
	});
	connect(m_insertButton, &QPushButton::clicked, this, [this]() {
		emit insertPathRequested(m_relPath);
	});
	connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
}

void AssetPreview::showImage(const QString &absPath, const QString &relPath) {
	m_relPath = relPath;
	const QFileInfo fi(absPath);
	QImageReader reader(absPath);
	const QSize size = reader.size();
	const QString kb = QString::number((fi.size() + 1023) / 1024) + QStringLiteral(" KB");
	const QString dash = QStringLiteral(" ") + QChar(0x2014) + QStringLiteral(" ");
	QImage image = reader.read();
	if (image.isNull()) {
		m_image->setPixmap(QPixmap());
		m_image->setText(tr("This picture could not be read: %1").arg(reader.errorString()));
		m_info->setText(fi.fileName() + dash + kb);
	} else {
		// Smaller ones are shown as they are: a sprite of a few pixels would
		// only be blurred by enlarging it (and pixel art, if it ever were
		// enlarged, would need Qt::FastTransformation to stay sharp).
		if (image.width() > maxShown.width() || image.height() > maxShown.height())
			image = image.scaled(maxShown, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		m_image->setText(QString());
		m_image->setPixmap(QPixmap::fromImage(image));
		const QSize px = size.isValid() ? size : image.size();
		m_info->setText(fi.fileName() + dash
			+ QStringLiteral("%1 %2 %3 px").arg(px.width()).arg(QChar(0x00D7)).arg(px.height()) + dash + kb);
	}
	setWindowTitle(fi.fileName());
	adjustSize();
	show();
	raise();
	activateWindow();
}

void AssetPreview::setInsertEnabled(bool enabled) {
	m_insertButton->setEnabled(enabled);
}
