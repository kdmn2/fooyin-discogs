#include "settingsdialog.h"

#include "client.h"
#include "core/fields.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
enum Column
{
    Tag = 0,
    Pattern,
    When,
};
}

SettingsDialog::SettingsDialog(Fooyin::SettingsManager* settings, Client* client,
                               std::function<void(const QString&)> saveToken, QWidget* parent)
    : QDialog{parent}
    , m_settings{settings}
    , m_client{client}
    , m_saveToken{std::move(saveToken)}
    , m_config{loadConfig(*settings)}
{
    setWindowTitle(tr("Discogs Tagger Settings"));

    auto* tabs = new QTabWidget(this);
    tabs->addTab(createGeneralTab(), tr("General"));
    tabs->addTab(createArtworkTab(), tr("Artwork"));
    tabs->addTab(createMappingsTab(), tr("Tag mappings"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
    resize(760, 520);
}

QCheckBox* SettingsDialog::option(const QString& text, bool Config::*member, QWidget* parent)
{
    auto* box = new QCheckBox(text, parent);
    box->setChecked(m_config.*member);
    m_options.append({box, member});
    return box;
}

QWidget* SettingsDialog::createGeneralTab()
{
    auto* page = new QWidget(this);

    m_token = new QLineEdit(m_client->token(), page);
    m_token->setEchoMode(QLineEdit::Password);

    auto* help = new QLabel(tr("Discogs requires a personal access token. Create one at "
                               "<a href=\"https://www.discogs.com/settings/developers\">"
                               "discogs.com/settings/developers</a>."),
                            page);
    help->setOpenExternalLinks(true);
    help->setWordWrap(true);

    auto* clear = new QPushButton(tr("Clear cached Discogs data"), page);
    QObject::connect(clear, &QPushButton::clicked, m_client, &Client::clearCache);

    auto* layout = new QFormLayout(page);
    layout->addRow(tr("Access token:"), m_token);
    layout->addRow(help);
    layout->addRow(option(tr("Use artist name variations as printed on the release"), &Config::useAnv, page));
    layout->addRow(option(tr("Move leading \"The\" to the end of artist names"), &Config::moveThe, page));
    layout->addRow(option(tr("Remove numeric suffixes from artist names, e.g. \"(2)\""), &Config::stripSuffix, page));
    layout->addRow(option(tr("Pad track numbers to two digits"), &Config::padTrackNumbers, page));
    layout->addRow(option(tr("Number each disc from 1"), &Config::numberPerDisc, page));
    layout->addRow(option(tr("Match files using duration"), &Config::matchDuration, page));
    layout->addRow(option(tr("Match files using track and disc number"), &Config::matchNumber, page));
    layout->addRow(option(tr("Skip video tracks (DVD, Blu-ray)"), &Config::skipVideo, page));
    layout->addRow(option(tr("Tag each part of a multi-part track (e.g. 3a, 3b) as a separate file"),
                          &Config::splitSubTracks, page));
    layout->addRow(option(tr("Search automatically when the tagger opens"), &Config::autoSearch, page));
    layout->addRow(clear);
    return page;
}

QWidget* SettingsDialog::createArtworkTab()
{
    auto* page   = new QWidget(this);
    m_albumName  = new QLineEdit(m_config.albumArtName, page);
    m_artistName = new QLineEdit(m_config.artistArtName, page);

    auto* layout = new QFormLayout(page);
    layout->addRow(option(tr("Save the front cover to the album folder"), &Config::saveAlbumArt, page));
    layout->addRow(tr("Cover file name:"), m_albumName);
    layout->addRow(option(tr("Also save all other release images"), &Config::albumArtAll, page));
    layout->addRow(option(tr("Overwrite existing image files"), &Config::albumArtOverwrite, page));
    layout->addRow(option(tr("Embed the front cover in the files"), &Config::embedAlbumArt, page));
    layout->addRow(option(tr("Save the artist picture to the album folder"), &Config::saveArtistArt, page));
    layout->addRow(tr("Artist file name:"), m_artistName);
    layout->addRow(option(tr("Overwrite an existing artist picture"), &Config::artistArtOverwrite, page));
    return page;
}

QWidget* SettingsDialog::createMappingsTab()
{
    auto* page = new QWidget(this);

    m_table = new QTableWidget(0, 3, page);
    m_table->setHorizontalHeaderLabels({tr("Tag"), tr("Format"), tr("Action")});
    m_table->horizontalHeader()->setSectionResizeMode(Pattern, QHeaderView::Stretch);
    m_table->setColumnWidth(Tag, 220);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->hide();
    fillMappings(m_config.mappings);

    auto* add    = new QPushButton(tr("Add"), page);
    auto* remove = new QPushButton(tr("Remove"), page);
    auto* up     = new QPushButton(tr("Up"), page);
    auto* down   = new QPushButton(tr("Down"), page);
    auto* reset  = new QPushButton(tr("Reset to defaults"), page);

    QObject::connect(add, &QPushButton::clicked, this, [this] {
        Mappings mappings = readMappings();
        mappings.append({.tag = u"NEW_TAG"_s, .format = {}});
        fillMappings(mappings);
        m_table->selectRow(m_table->rowCount() - 1);
        m_table->editItem(m_table->item(m_table->rowCount() - 1, Tag));
    });
    QObject::connect(remove, &QPushButton::clicked, this, [this] {
        if(const int row = m_table->currentRow(); row >= 0) {
            m_table->removeRow(row);
        }
    });
    QObject::connect(up, &QPushButton::clicked, this, [this] { moveMapping(-1); });
    QObject::connect(down, &QPushButton::clicked, this, [this] { moveMapping(1); });
    QObject::connect(reset, &QPushButton::clicked, this, [this] { fillMappings(defaultMappings()); });

    auto* buttons = new QHBoxLayout();
    for(auto* button : {add, remove, up, down}) {
        buttons->addWidget(button);
    }
    buttons->addStretch();
    buttons->addWidget(reset);

    auto* help = new QLabel(
        tr("%field% joins multiple values; %<field>% writes them as separate values; [ ] hides text when its "
           "fields are empty.\nFunctions: $join $first $if $if2 $unique $upper $lower $caps $trim $replace $num "
           "$left $contains. Quote literal ( ) , with 'quotes'.\nHover here to list the fields."),
        page);
    help->setWordWrap(true);
    help->setToolTip(fieldNames().join(u"\n"_s));

    auto* layout = new QVBoxLayout(page);
    layout->addWidget(m_table);
    layout->addLayout(buttons);
    layout->addWidget(help);
    return page;
}

void SettingsDialog::fillMappings(const Mappings& mappings)
{
    m_table->setRowCount(0);
    for(const Mapping& mapping : mappings) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto* tag = new QTableWidgetItem(mapping.tag);
        tag->setFlags(tag->flags() | Qt::ItemIsUserCheckable);
        tag->setCheckState(mapping.enabled ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(row, Tag, tag);
        m_table->setItem(row, Pattern, new QTableWidgetItem(mapping.format));

        auto* action = new QComboBox(m_table);
        action->addItems({tr("Write (empty only)"), tr("Update (existing only)"), tr("Write and update")});
        action->setCurrentIndex(static_cast<int>(mapping.action));
        m_table->setCellWidget(row, When, action);
    }
    m_table->resizeColumnToContents(When);
}

Mappings SettingsDialog::readMappings() const
{
    Mappings mappings;
    for(int row{0}; row < m_table->rowCount(); ++row) {
        const auto* action = qobject_cast<QComboBox*>(m_table->cellWidget(row, When));
        mappings.append({.tag     = m_table->item(row, Tag)->text().trimmed().toUpper(),
                         .format  = m_table->item(row, Pattern)->text(),
                         .enabled = m_table->item(row, Tag)->checkState() == Qt::Checked,
                         .action  = static_cast<Action>(action->currentIndex())});
    }
    return mappings;
}

void SettingsDialog::moveMapping(int offset)
{
    const int row    = m_table->currentRow();
    const int target = row + offset;
    if(row < 0 || target < 0 || target >= m_table->rowCount()) {
        return;
    }
    Mappings mappings = readMappings();
    mappings.swapItemsAt(row, target);
    fillMappings(mappings);
    m_table->selectRow(target);
}

void SettingsDialog::accept()
{
    const Mappings mappings = readMappings();
    for(const Mapping& mapping : mappings) {
        QString error = mapping.tag.isEmpty() ? tr("A tag name is empty.") : QString{};
        if(error.isEmpty()) {
            error = Format{mapping.format}.error();
        }
        if(!error.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), u"%1: %2"_s.arg(mapping.tag, error));
            return;
        }
    }

    for(const auto& [box, member] : std::as_const(m_options)) {
        m_config.*member = box->isChecked();
    }
    m_config.albumArtName  = m_albumName->text().trimmed();
    m_config.artistArtName = m_artistName->text().trimmed();
    m_config.mappings      = mappings;
    saveConfig(*m_settings, m_config);

    if(m_token->text().trimmed() != m_client->token()) {
        m_client->setToken(m_token->text());
        m_saveToken(m_client->token());
    }

    QDialog::accept();
}
} // namespace Discogs
